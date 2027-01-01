// The world's buildings: gzip, PMTiles and vector tiles read; footprints and
// their heights; roofs cut into triangles; a tile made into a mesh; and the
// archive fetched a range at a time and kept (world/buildings.hpp,
// gfx/building_mesh.hpp).

#include "harness.hpp"

#include "gfx/building_mesh.hpp"
#include "world/buildings.hpp"
#include "world/inflate.hpp"
#include "world/pmtiles.hpp"
#include "world/vector_tile.hpp"
#include "world/zip.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <map>
#include <numbers>
#include <set>
#include <string>
#include <tuple>
#include <vector>

using glideslope::test::check;
using glideslope::test::fail;
namespace world = glideslope::world;
namespace gfx = glideslope::gfx;

namespace {

using Bytes = std::vector<std::uint8_t>;

Bytes bytes_of(const std::string& s) {
    return Bytes(s.begin(), s.end());
}

void put_le32(Bytes& out, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    }
}

// A gzip member of `data` in stored DEFLATE blocks, with the header fields
// `flags` asks for (FHCRC 0x02, FEXTRA 0x04, FNAME 0x08, FCOMMENT 0x10).
Bytes gzip_stored(const Bytes& data, unsigned flags = 0) {
    Bytes out{0x1f, 0x8b, 0x08, static_cast<std::uint8_t>(flags), 0, 0, 0, 0, 0, 0xff};
    if ((flags & 0x04) != 0) {
        out.insert(out.end(), {3, 0, 'x', 'y', 'z'});
    }
    if ((flags & 0x08) != 0) {
        out.insert(out.end(), {'t', 'i', 'l', 'e', 0});
    }
    if ((flags & 0x10) != 0) {
        out.insert(out.end(), {'a', ' ', 'c', 'o', 'm', 'm', 'e', 'n', 't', 0});
    }
    if ((flags & 0x02) != 0) {
        const std::uint32_t crc = world::crc32(out);
        out.push_back(static_cast<std::uint8_t>(crc));
        out.push_back(static_cast<std::uint8_t>(crc >> 8));
    }
    std::size_t at = 0;
    do {
        const std::size_t n = std::min<std::size_t>(65535, data.size() - at);
        const bool final = at + n == data.size();
        out.push_back(final ? 1 : 0);
        out.push_back(static_cast<std::uint8_t>(n));
        out.push_back(static_cast<std::uint8_t>(n >> 8));
        out.push_back(static_cast<std::uint8_t>(~n));
        out.push_back(static_cast<std::uint8_t>(~n >> 8));
        out.insert(out.end(), data.begin() + static_cast<std::ptrdiff_t>(at),
                   data.begin() + static_cast<std::ptrdiff_t>(at + n));
        at += n;
    } while (at < data.size());
    put_le32(out, world::crc32(data));
    put_le32(out, static_cast<std::uint32_t>(data.size()));
    return out;
}

const std::string python_text =
    "glideslope reads the world's buildings a range at a time, glideslope reads them again";

// gzip.compress(python_text, compresslevel=9, mtime=0), Python 3.12.
const Bytes python_plain{
    0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x03, 0x6d, 0xcb, 0xc1, 0x0d,
    0x80, 0x40, 0x08, 0x04, 0xc0, 0x56, 0xf6, 0xe7, 0xc7, 0xa6, 0xd6, 0x40, 0x90, 0x84,
    0xbb, 0x33, 0x80, 0xb1, 0x7d, 0x2d, 0xc0, 0xdf, 0x7c, 0xc6, 0xc2, 0x45, 0x2b, 0xd6,
    0xa5, 0x48, 0xa5, 0x14, 0xfa, 0x54, 0x3c, 0x2b, 0x43, 0xb6, 0xc2, 0x71, 0x7b, 0x88,
    0x4f, 0x2b, 0x10, 0xc9, 0x69, 0x0a, 0xf6, 0xc7, 0xf6, 0xa1, 0x3b, 0xec, 0x67, 0x0e,
    0xd0, 0xe8, 0xf3, 0x05, 0x78, 0x87, 0x3b, 0x33, 0x55, 0x00, 0x00, 0x00};
// The same through gzip.GzipFile(filename="buildings.mvt", mtime=0): FNAME set.
const Bytes python_named{
    0x1f, 0x8b, 0x08, 0x08, 0x00, 0x00, 0x00, 0x00, 0x02, 0xff, 0x62, 0x75, 0x69, 0x6c,
    0x64, 0x69, 0x6e, 0x67, 0x73, 0x2e, 0x6d, 0x76, 0x74, 0x00, 0x6d, 0xcb, 0xc1, 0x0d,
    0x80, 0x40, 0x08, 0x04, 0xc0, 0x56, 0xf6, 0xe7, 0xc7, 0xa6, 0xd6, 0x40, 0x90, 0x84,
    0xbb, 0x33, 0x80, 0xb1, 0x7d, 0x2d, 0xc0, 0xdf, 0x7c, 0xc6, 0xc2, 0x45, 0x2b, 0xd6,
    0xa5, 0x48, 0xa5, 0x14, 0xfa, 0x54, 0x3c, 0x2b, 0x43, 0xb6, 0xc2, 0x71, 0x7b, 0x88,
    0x4f, 0x2b, 0x10, 0xc9, 0x69, 0x0a, 0xf6, 0xc7, 0xf6, 0xa1, 0x3b, 0xec, 0x67, 0x0e,
    0xd0, 0xe8, 0xf3, 0x05, 0x78, 0x87, 0x3b, 0x33, 0x55, 0x00, 0x00, 0x00};

template <typename F> bool refused(F&& f) {
    try {
        f();
    } catch (const std::exception&) {
        return true;
    }
    return false;
}

// **An archive made here**: tiles at (z, x, y), gzipped, with their
// directory split into leaves of `leaf_size` entries under the root; two
// tiles of the same bytes one after the other share one entry's run.
struct Made {
    Bytes bytes;
    int leaves = 0;
};
Made make_archive(const std::map<std::tuple<unsigned, std::uint32_t, std::uint32_t>, Bytes>& tiles,
                  std::size_t leaf_size) {
    std::map<std::uint64_t, Bytes> by_id;
    for (const auto& [zxy, bytes] : tiles) {
        by_id[world::pmtiles_tile_id(std::get<0>(zxy), std::get<1>(zxy), std::get<2>(zxy))] =
            gzip_stored(bytes);
    }
    Bytes data;
    std::vector<world::PmtilesEntry> entries;
    for (const auto& [id, gz] : by_id) {
        if (!entries.empty() && entries.back().tile_id + entries.back().run_length == id &&
            Bytes(data.end() - entries.back().length, data.end()) == gz) {
            ++entries.back().run_length;
            continue;
        }
        entries.push_back({id, data.size(), static_cast<std::uint32_t>(gz.size()), 1});
        data.insert(data.end(), gz.begin(), gz.end());
    }
    Bytes leaves;
    std::vector<world::PmtilesEntry> root;
    Made made;
    for (std::size_t i = 0; i < entries.size(); i += leaf_size) {
        const std::vector<world::PmtilesEntry> leaf(
            entries.begin() + static_cast<std::ptrdiff_t>(i),
            entries.begin() + static_cast<std::ptrdiff_t>(std::min(entries.size(), i + leaf_size)));
        const Bytes gz = gzip_stored(world::write_pmtiles_directory(leaf));
        root.push_back({leaf.front().tile_id, leaves.size(), static_cast<std::uint32_t>(gz.size()), 0});
        leaves.insert(leaves.end(), gz.begin(), gz.end());
        ++made.leaves;
    }
    const Bytes root_gz = gzip_stored(world::write_pmtiles_directory(root));
    world::PmtilesHeader h;
    h.root_offset = world::pmtiles_header_bytes;
    h.root_length = root_gz.size();
    h.tile_data_offset = h.root_offset + h.root_length;
    h.tile_data_length = data.size();
    h.leaf_offset = h.tile_data_offset + h.tile_data_length;
    h.leaf_length = leaves.size();
    h.internal_compression = world::PmtilesCompression::gzip;
    h.tile_compression = world::PmtilesCompression::gzip;
    h.tile_type = 1;
    h.min_zoom = 0;
    h.max_zoom = 14;
    made.bytes = world::write_pmtiles_header(h);
    made.bytes.insert(made.bytes.end(), root_gz.begin(), root_gz.end());
    made.bytes.insert(made.bytes.end(), data.begin(), data.end());
    made.bytes.insert(made.bytes.end(), leaves.begin(), leaves.end());
    return made;
}

world::PmtilesRead reader(const Bytes& archive, int* reads = nullptr) {
    return [&archive, reads](std::uint64_t offset, std::uint64_t length) {
        if (reads != nullptr) {
            ++*reads;
        }
        if (offset >= archive.size()) {
            return Bytes();
        }
        const std::uint64_t n = std::min<std::uint64_t>(length, archive.size() - offset);
        return Bytes(archive.begin() + static_cast<std::ptrdiff_t>(offset),
                     archive.begin() + static_cast<std::ptrdiff_t>(offset + n));
    };
}

// A square building's feature, its corners on the tile's grid, y down, wound
// as an exterior is (positive area).
world::TileFeature square(std::int64_t x0, std::int64_t y0, std::int64_t x1, std::int64_t y1) {
    world::TileFeature f;
    f.type = world::TileGeometry::polygon;
    f.polygons.push_back({{{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}}});
    return f;
}

double area_of_triangles(const std::vector<std::array<double, 2>>& points,
                         const std::vector<std::uint32_t>& triangles, bool& all_anticlockwise) {
    double area = 0;
    all_anticlockwise = true;
    for (std::size_t i = 0; i < triangles.size(); i += 3) {
        const auto& a = points[triangles[i]];
        const auto& b = points[triangles[i + 1]];
        const auto& c = points[triangles[i + 2]];
        const double t = ((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])) / 2;
        if (t <= 0) {
            all_anticlockwise = false;
        }
        area += t;
    }
    return area;
}

using Ring2 = std::vector<std::array<double, 2>>;

Ring2 rectangle(double x0, double y0, double x1, double y1) {
    return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
}

} // namespace

GLIDESLOPE_TEST(a_gzip_member_pythons_gzip_made_inflates_to_its_text_named_or_not) {
    for (const Bytes* member : {&python_plain, &python_named}) {
        check(world::inflate_gzip(*member, 1 << 20) == bytes_of(python_text),
              "Python's gzip member inflates to the text it was made from");
    }
}

GLIDESLOPE_TEST(every_gzip_header_field_is_read_past_and_every_damaged_member_is_refused) {
    const Bytes data = bytes_of(python_text + python_text);
    // Every combination of the four optional fields: 16.
    int combinations = 0;
    for (unsigned flags = 0; flags < 32; flags += 2) {
        const Bytes member = gzip_stored(data, flags);
        check(world::inflate_gzip(member, 1 << 20) == data,
              "a member with flags " + std::to_string(flags) + " inflates");
        ++combinations;
    }
    check(combinations == 16, "16 combinations of the header's optional fields");
    const Bytes member = gzip_stored(data, 0x1e);
    for (std::size_t n = 0; n < member.size(); ++n) {
        check(refused([&] { world::inflate_gzip(std::span(member).first(n), 1 << 20); }),
              "a member cut to " + std::to_string(n) + " bytes is refused");
    }
    const auto refused_with = [&](std::size_t at, std::uint8_t x, const char* what) {
        Bytes bad = member;
        bad[at] ^= x;
        check(refused([&] { world::inflate_gzip(bad, 1 << 20); }), what);
    };
    refused_with(0, 0x01, "a member whose magic is wrong is refused");
    refused_with(2, 0x01, "a member that is not DEFLATE is refused");
    refused_with(3, 0x20, "a member with a reserved flag set is refused");
    refused_with(member.size() - 8, 0x01, "a member whose CRC-32 is wrong is refused");
    refused_with(member.size() - 4, 0x01, "a member whose length is wrong is refused");
    Bytes header_crc = gzip_stored(data, 0x02);
    header_crc[10] ^= 0x01;
    check(refused([&] { world::inflate_gzip(header_crc, 1 << 20); }),
          "a member whose header CRC is wrong is refused");
    Bytes trailing = member;
    trailing.push_back(0);
    check(refused([&] { world::inflate_gzip(trailing, 1 << 20); }),
          "a member with a byte after it is refused");
    check(refused([&] { world::inflate_gzip(member, data.size() - 1); }),
          "a member inflating past its limit is refused");
}

GLIDESLOPE_TEST(every_tile_of_the_first_eight_zoom_levels_has_its_own_pmtiles_id_in_hilbert_order) {
    // The spec's own figures (PMTiles v3, spec.md and its tests).
    check(world::pmtiles_tile_id(0, 0, 0) == 0, "tile 0/0/0 is id 0");
    check(world::pmtiles_tile_id(1, 0, 0) == 1, "tile 1/0/0 is id 1");
    check(world::pmtiles_tile_id(1, 0, 1) == 2, "tile 1/0/1 is id 2");
    check(world::pmtiles_tile_id(1, 1, 1) == 3, "tile 1/1/1 is id 3");
    check(world::pmtiles_tile_id(1, 1, 0) == 4, "tile 1/1/0 is id 4");
    check(world::pmtiles_tile_id(2, 0, 0) == 5, "tile 2/0/0 is id 5");
    check(world::pmtiles_tile_id(12, 3423, 1763) == 19078479, "tile 12/3423/1763 is id 19078479");
    std::uint64_t first = 0;
    std::size_t walked = 0;
    for (unsigned z = 0; z <= 7; ++z) {
        const std::uint32_t n = 1u << z;
        std::vector<std::pair<std::uint64_t, std::array<std::uint32_t, 2>>> ids;
        for (std::uint32_t x = 0; x < n; ++x) {
            for (std::uint32_t y = 0; y < n; ++y) {
                ids.push_back({world::pmtiles_tile_id(z, x, y), {x, y}});
            }
        }
        std::sort(ids.begin(), ids.end());
        // The level's ids are exactly the n * n after every level above.
        for (std::size_t i = 0; i < ids.size(); ++i) {
            check(ids[i].first == first + i,
                  "zoom " + std::to_string(z) + "'s ids fill their range once each");
        }
        // Along the Hilbert curve, each tile is beside the one before it.
        for (std::size_t i = 1; i < ids.size(); ++i) {
            const auto [ax, ay] = ids[i - 1].second;
            const auto [bx, by] = ids[i].second;
            const std::uint32_t d = (ax > bx ? ax - bx : bx - ax) + (ay > by ? ay - by : by - ay);
            check(d == 1, "zoom " + std::to_string(z) + ": consecutive ids are neighbours");
        }
        first += ids.size();
        walked += ids.size();
    }
    check(walked == 21845, "21,845 tiles walked, every tile of zooms 0 to 7");
    check(refused([] { world::pmtiles_tile_id(3, 8, 0); }), "a tile off its level is refused");
    check(refused([] { world::pmtiles_tile_id(27, 0, 0); }), "zoom 27 is refused");
}

GLIDESLOPE_TEST(a_pmtiles_directory_reads_back_as_written_and_every_cut_short_one_is_refused) {
    std::vector<world::PmtilesEntry> entries;
    std::uint64_t id = 7;
    std::uint64_t offset = 0;
    for (int i = 0; i < 200; ++i) {
        const auto length = static_cast<std::uint32_t>(100 + (i * 37) % 900);
        const std::uint32_t run = i % 5 == 0 ? 0 : static_cast<std::uint32_t>(1 + i % 3);
        // Every third entry's bytes do not follow the one before's.
        if (i % 3 == 0) {
            offset += 12345;
        }
        entries.push_back({id, offset, length, run});
        offset += length;
        id += 1 + static_cast<std::uint64_t>(i % 4) * 1000;
    }
    const Bytes written = world::write_pmtiles_directory(entries);
    check(world::read_pmtiles_directory(written) == entries,
          "200 entries read back as they were written");
    for (std::size_t n = 0; n < written.size(); ++n) {
        check(refused([&] { world::read_pmtiles_directory(std::span(written).first(n)); }),
              "a directory cut to " + std::to_string(n) + " bytes is refused");
    }
    Bytes trailing = written;
    trailing.push_back(0);
    check(refused([&] { world::read_pmtiles_directory(trailing); }),
          "a directory running on past its entries is refused");
}

GLIDESLOPE_TEST(a_pmtiles_archive_finds_every_tile_it_holds_through_its_leaves_and_none_it_does_not) {
    std::map<std::tuple<unsigned, std::uint32_t, std::uint32_t>, Bytes> tiles;
    // A 16 by 16 block at zoom 14, every other tile held; and a run of two
    // tiles of the same bytes, one after the other along the curve.
    const std::uint32_t x0 = 15064;
    const std::uint32_t y0 = 9824;
    for (std::uint32_t dx = 0; dx < 16; ++dx) {
        for (std::uint32_t dy = 0; dy < 16; ++dy) {
            if ((dx + dy) % 2 == 0) {
                tiles[{14, x0 + dx, y0 + dy}] =
                    bytes_of("tile " + std::to_string(x0 + dx) + "," + std::to_string(y0 + dy));
            }
        }
    }
    tiles[{3, 0, 0}] = bytes_of("the same");
    tiles[{3, 0, 1}] = bytes_of("the same");
    const Made made = make_archive(tiles, 16);
    check(made.leaves == 9, "129 entries in 9 leaves of 16");
    int reads = 0;
    world::PmtilesArchive archive(reader(made.bytes, &reads));
    std::size_t found = 0;
    std::size_t none = 0;
    for (std::uint32_t dx = 0; dx < 16; ++dx) {
        for (std::uint32_t dy = 0; dy < 16; ++dy) {
            const auto t = archive.tile(14, x0 + dx, y0 + dy);
            const auto held = tiles.find({14, x0 + dx, y0 + dy});
            if (held == tiles.end()) {
                check(!t, "a tile the archive has not is had as none");
                ++none;
            } else {
                check(t && *t == held->second, "a tile the archive has is had whole");
                ++found;
            }
        }
    }
    check(found == 128 && none == 128, "the block's 256 tiles walked: 128 held, 128 not");
    check(archive.tile(3, 0, 0) == bytes_of("the same") &&
              archive.tile(3, 0, 1) == bytes_of("the same"),
          "both tiles of a run are had");
    check(!archive.tile(3, 1, 1), "the tile after a run is not in it");
    check(!archive.tile(15, 0, 0), "a tile past the archive's finest zoom is none");
    // One read for the start, each leaf once, each tile held once: the
    // leaves are kept.
    check(reads == 1 + made.leaves + 128 + 2, "the start, each leaf and each tile read once: " +
                                                   std::to_string(reads) + " reads");
    check(archive.leaves_held() == static_cast<std::size_t>(made.leaves), "every leaf kept");
}

GLIDESLOPE_TEST(a_pmtiles_archive_whose_root_or_leaves_are_damaged_is_refused) {
    std::map<std::tuple<unsigned, std::uint32_t, std::uint32_t>, Bytes> tiles{
        {{14, 100, 100}, bytes_of("a")}, {{14, 101, 100}, bytes_of("b")}};
    const Made made = make_archive(tiles, 1);
    const world::PmtilesHeader h = world::read_pmtiles_header(made.bytes);
    const auto damaged = [&](std::size_t at) {
        Bytes bad = made.bytes;
        bad[at] ^= 0x40;
        world::PmtilesArchive archive(reader(bad));
        return refused([&] {
            archive.tile(14, 100, 100);
            archive.tile(14, 101, 100);
        });
    };
    check(damaged(0), "an archive whose magic is wrong is refused");
    check(damaged(7), "an archive of another version is refused");
    check(damaged(static_cast<std::size_t>(h.root_offset + h.root_length - 6)),
          "an archive whose root fails its CRC is refused");
    check(damaged(static_cast<std::size_t>(h.leaf_offset + h.leaf_length - 6)),
          "an archive whose leaf fails its CRC is refused");
    Bytes brotli = made.bytes;
    brotli[98] = 3;
    world::PmtilesArchive b(reader(brotli));
    check(refused([&] { b.tile(14, 100, 100); }), "tiles compressed with Brotli are refused");
}

GLIDESLOPE_TEST(a_pmtiles_archive_whose_leaves_hold_leaves_finds_every_tile_past_the_leaves_it_keeps) {
    // 200 tiles, each in a leaf of its own; the leaves in 20 directories of
    // ten, themselves leaves; the root names those. Reading all 200 holds
    // more leaves than PmtilesArchive::max_leaves, so they are let go with
    // an entry of one still being read.
    std::vector<Bytes> payload;
    Bytes data;
    std::vector<world::PmtilesEntry> tiles;
    for (std::uint32_t i = 0; i < 200; ++i) {
        const Bytes gz = gzip_stored(bytes_of("deep " + std::to_string(i)));
        tiles.push_back({world::pmtiles_tile_id(14, 1000 + i, 2000), data.size(),
                         static_cast<std::uint32_t>(gz.size()), 1});
        data.insert(data.end(), gz.begin(), gz.end());
    }
    std::sort(tiles.begin(), tiles.end(),
              [](const auto& a, const auto& b) { return a.tile_id < b.tile_id; });
    Bytes leaves;
    std::vector<world::PmtilesEntry> singles;
    for (const world::PmtilesEntry& t : tiles) {
        const Bytes gz = gzip_stored(world::write_pmtiles_directory({t}));
        singles.push_back({t.tile_id, leaves.size(), static_cast<std::uint32_t>(gz.size()), 0});
        leaves.insert(leaves.end(), gz.begin(), gz.end());
    }
    std::vector<world::PmtilesEntry> root;
    for (std::size_t i = 0; i < singles.size(); i += 10) {
        const std::vector<world::PmtilesEntry> group(
            singles.begin() + static_cast<std::ptrdiff_t>(i),
            singles.begin() + static_cast<std::ptrdiff_t>(i + 10));
        const Bytes gz = gzip_stored(world::write_pmtiles_directory(group));
        root.push_back({group.front().tile_id, leaves.size(), static_cast<std::uint32_t>(gz.size()), 0});
        leaves.insert(leaves.end(), gz.begin(), gz.end());
    }
    const Bytes root_gz = gzip_stored(world::write_pmtiles_directory(root));
    world::PmtilesHeader h;
    h.root_offset = world::pmtiles_header_bytes;
    h.root_length = root_gz.size();
    h.tile_data_offset = h.root_offset + h.root_length;
    h.tile_data_length = data.size();
    h.leaf_offset = h.tile_data_offset + data.size();
    h.leaf_length = leaves.size();
    h.internal_compression = world::PmtilesCompression::gzip;
    h.tile_compression = world::PmtilesCompression::gzip;
    h.max_zoom = 14;
    Bytes archive_bytes = world::write_pmtiles_header(h);
    archive_bytes.insert(archive_bytes.end(), root_gz.begin(), root_gz.end());
    archive_bytes.insert(archive_bytes.end(), data.begin(), data.end());
    archive_bytes.insert(archive_bytes.end(), leaves.begin(), leaves.end());
    world::PmtilesArchive archive(reader(archive_bytes));
    std::size_t found = 0;
    for (std::uint32_t i = 0; i < 200; ++i) {
        const auto t = archive.tile(14, 1000 + i, 2000);
        check(t == bytes_of("deep " + std::to_string(i)), "a tile two leaves down is had whole");
        ++found;
    }
    check(found == 200, "all 200 tiles read");
    check(archive.leaves_held() <= world::PmtilesArchive::max_leaves,
          "the leaves held stay within their bound");
}

GLIDESLOPE_TEST(a_vector_tile_reads_back_every_layer_feature_property_and_ring_written) {
    world::TileLayer buildings;
    buildings.name = "building";
    buildings.extent = 4096;
    world::TileFeature f = square(100, 100, 300, 400);
    // A hole, wound the other way.
    f.polygons[0].rings.push_back({{150, 150}, {150, 200}, {200, 200}, {200, 150}});
    // A second polygon of the same feature.
    f.polygons.push_back({{{{1000, 1000}, {1100, 1000}, {1100, 1100}}}});
    f.properties["height"] = 42.5;
    f.properties["num_floors"] = std::int64_t{12};
    f.properties["names"] = std::string("Tower");
    f.properties["has_parts"] = false;
    f.properties["below"] = std::int64_t{-3};
    buildings.features.push_back(f);
    world::TileFeature g = square(-50, -50, 4200, 20);
    g.properties["height"] = 42.5; // a value shared with f's
    buildings.features.push_back(g);
    world::TileLayer other;
    other.name = "other";
    other.extent = 512;
    other.features.push_back(square(1, 1, 2, 2));
    const Bytes tile = world::write_vector_tile({buildings, other});

    const std::vector<world::TileLayer> all = world::read_vector_tile(tile);
    check(all.size() == 2 && all[0].name == "building" && all[1].name == "other",
          "both layers read, in order");
    check(all[1].extent == 512, "a layer's extent is read");
    const world::TileFeature& r = all[0].features.at(0);
    check(r.polygons == f.polygons, "a feature's polygons, hole and all, read back");
    check(r.properties == f.properties, "a feature's properties of every kind read back");
    check(all[0].features.at(1).polygons == g.polygons,
          "a polygon past the tile's edges reads back as it was written");
    check(world::number_of(r, "num_floors") == 12.0 && world::number_of(r, "height") == 42.5 &&
              !world::number_of(r, "names") && world::truth_of(r, "has_parts") == false,
          "properties are had as numbers and truths");
    const std::vector<world::TileLayer> wanted = world::read_vector_tile(tile, {"other"});
    check(wanted.size() == 1 && wanted[0].name == "other", "only the layers wanted are read");
    // Cut anywhere, a tile is refused or read as less: never as the whole.
    std::size_t cuts_refused = 0;
    for (std::size_t n = 0; n < tile.size(); ++n) {
        try {
            const auto partial = world::read_vector_tile(std::span(tile).first(n));
            check(partial.size() < 2 || partial[1].features.empty() ||
                      partial[0].features.size() < 2,
                  "a tile cut short is never read whole");
        } catch (const world::VectorTileError&) {
            ++cuts_refused;
        }
    }
    check(cuts_refused > tile.size() / 2,
          "most cuts of a tile are refused: " + std::to_string(cuts_refused));
}

GLIDESLOPE_TEST(a_buildings_height_is_its_own_or_its_floors_or_two_storeys_and_what_is_not_drawn_is_left_out) {
    // Every combination of what a building may say of its height and bottom,
    // and whether it is an outline with parts or underground, in both layers.
    struct Case {
        std::optional<double> height, floors, min_height, min_floor;
        bool has_parts, underground;
    };
    std::vector<Case> cases;
    for (const auto height : {std::optional<double>{}, std::optional<double>{30.0},
                              std::optional<double>{0.0}, std::optional<double>{2000.0}}) {
        for (const auto floors : {std::optional<double>{}, std::optional<double>{4.0}}) {
            for (const auto min_height : {std::optional<double>{}, std::optional<double>{9.0}}) {
                for (const auto min_floor : {std::optional<double>{}, std::optional<double>{2.0}}) {
                    for (const bool parts : {false, true}) {
                        for (const bool under : {false, true}) {
                            cases.push_back({height, floors, min_height, min_floor, parts, under});
                        }
                    }
                }
            }
        }
    }
    check(cases.size() == 4 * 2 * 2 * 2 * 2 * 2, "128 combinations");
    std::size_t walked = 0;
    for (const char* layer_name : {"building", "building_part"}) {
        for (const Case& c : cases) {
            world::TileLayer layer;
            layer.name = layer_name;
            world::TileFeature f = square(1000, 1000, 2000, 2000);
            if (c.height) f.properties["height"] = *c.height;
            if (c.floors) f.properties["num_floors"] = std::int64_t(*c.floors);
            if (c.min_height) f.properties["min_height"] = *c.min_height;
            if (c.min_floor) f.properties["min_floor"] = std::int64_t(*c.min_floor);
            f.properties["has_parts"] = c.has_parts;
            f.properties["is_underground"] = c.underground;
            layer.features.push_back(f);
            const world::TileFootprints got =
                world::footprints_in_tile(world::write_vector_tile({layer}), 14, 15073, 9831);
            ++walked;
            const bool outline_of_parts = c.has_parts && std::string(layer_name) == "building";
            if (c.underground) {
                check(got.footprints.empty() && got.underground == 1, "underground is left out");
                continue;
            }
            if (outline_of_parts) {
                check(got.footprints.empty() && got.outlines_of_parts == 1,
                      "an outline with parts is left to them");
                continue;
            }
            check(got.footprints.size() == 1, "a building above ground is had");
            double height = world::unknown_height_m;
            if (c.height && *c.height > 0) {
                height = *c.height;
            } else if (c.floors) {
                height = *c.floors * world::metres_a_floor;
            }
            if (height > world::tallest_believed_m) {
                height = world::unknown_height_m;
            }
            double bottom = 0;
            if (c.min_height) {
                bottom = *c.min_height;
            } else if (c.min_floor) {
                bottom = *c.min_floor * world::metres_a_floor;
            }
            if (bottom >= height) {
                bottom = 0;
            }
            check(got.footprints[0].height_m == height,
                  "its height is its own, else its floors', else two storeys");
            check(got.footprints[0].min_height_m == bottom,
                  "its bottom is its own, else its floors', and below its top");
        }
    }
    check(walked == 256, "every combination in both layers walked: 256");
}

GLIDESLOPE_TEST(a_building_across_a_tile_edge_is_had_in_halves_that_make_its_whole) {
    // One building 1,000 cells square across the edge between tiles x and x+1,
    // as each tile's own grid says it, with its buffer past the edge.
    const std::uint32_t x = 15073;
    const std::uint32_t y = 9831;
    // About the ring's first point: at 151 degrees east the surveyor's
    // formula of the places themselves cancels away a part in ten million
    // of so small an area, past the test's part in a billion in a release
    // build's rounding (CI run 53111160791).
    const auto area_deg = [](const world::Footprint& f) {
        Ring2 ring;
        const auto& first = f.rings[0][0];
        for (const auto& p : f.rings[0]) {
            ring.push_back({p[1] - first[1], p[0] - first[0]});
        }
        return std::abs(world::signed_area(ring));
    };
    const auto one = [&](std::uint32_t tx, world::TileFeature f) {
        world::TileLayer layer;
        layer.name = "building";
        layer.features.push_back(std::move(f));
        return world::footprints_in_tile(world::write_vector_tile({layer}), 14, tx, y);
    };
    const world::TileFootprints left = one(x, square(3596, 1000, 4596, 2000));
    const world::TileFootprints right = one(x + 1, square(-500, 1000, 500, 2000));
    check(left.footprints.size() == 1 && right.footprints.size() == 1, "each tile has its half");
    // The whole, as one tile's grid would say it were it all on it.
    const world::TileFootprints whole_tile = one(x, square(1000, 1000, 2000, 2000));
    const double whole = area_deg(whole_tile.footprints[0]);
    const double halves = area_deg(left.footprints[0]) + area_deg(right.footprints[0]);
    check(std::abs(halves - whole) < whole * 1e-9,
          "the halves make the whole, once: " + std::to_string(halves / whole));
    // A building wholly past the tile's edges is in neither's drawing of it.
    check(one(x, square(4200, 100, 4300, 200)).footprints.empty(),
          "a building in the buffer alone is left to the tile it is in");
}

GLIDESLOPE_TEST(every_polygon_of_the_set_is_cut_into_triangles_covering_exactly_its_area) {
    // Convex and not, with holes and without, with points on a line and
    // points repeated: each from every vertex it could start at, wound both
    // ways.
    std::vector<std::pair<std::string, std::vector<Ring2>>> set;
    set.push_back({"triangle", {{{0, 0}, {4, 0}, {0, 3}}}});
    set.push_back({"square", {rectangle(0, 0, 10, 10)}});
    set.push_back({"L", {{{0, 0}, {10, 0}, {10, 3}, {3, 3}, {3, 10}, {0, 10}}}});
    set.push_back({"U", {{{0, 0}, {9, 0}, {9, 9}, {6, 9}, {6, 3}, {3, 3}, {3, 9}, {0, 9}}}});
    Ring2 comb{{0, 0}, {21, 0}};
    for (int t = 10; t >= 0; --t) {
        comb.push_back({2.0 * t + 1, 10});
        comb.push_back({2.0 * t, 10});
        if (t > 0) {
            comb.push_back({2.0 * t, 2});
            comb.push_back({2.0 * t - 1, 2});
        }
    }
    set.push_back({"comb of eleven teeth", {comb}});
    Ring2 star;
    for (int k = 0; k < 32; ++k) {
        const double r = k % 2 == 0 ? 10.0 : 3.0;
        const double a = k * std::numbers::pi / 16;
        star.push_back({r * std::cos(a), r * std::sin(a)});
    }
    set.push_back({"star of sixteen points", {star}});
    set.push_back({"square with a hole", {rectangle(0, 0, 10, 10), rectangle(3, 3, 7, 7)}});
    set.push_back({"courtyards",
                   {rectangle(0, 0, 30, 20), rectangle(2, 2, 8, 8), rectangle(12, 2, 18, 8),
                    rectangle(22, 2, 28, 8), rectangle(2, 12, 28, 18)}});
    set.push_back({"L with a hole", {{{0, 0}, {10, 0}, {10, 4}, {4, 4}, {4, 10}, {0, 10}},
                                     rectangle(1, 1, 3, 3)}});
    set.push_back({"points on its sides", {{{0, 0}, {5, 0}, {10, 0}, {10, 5}, {10, 10}, {0, 10}}}});
    set.push_back({"points repeated", {{{0, 0}, {10, 0}, {10, 0}, {10, 10}, {0, 10}, {0, 0}}}});
    // A courtyard touching its building's outline at a corner: over Sydney's
    // centre one building in 95,819 was so (2027-01-01), and a bridge from
    // anywhere else crossed what it touched.
    set.push_back({"a hole touching the exterior at a vertex",
                   {{{0, 0}, {10, 0}, {10, 10}, {5, 10}, {0, 10}},
                    {{5, 10}, {7, 6}, {3, 6}}}});
    // The building over Sydney's centre whose courtyard touches its outline,
    // in metres east and north of its first point (-33.8264960,151.1568600),
    // as the live test below read it on 2027-01-01.
    set.push_back({"Sydney's building whose courtyard touches its outline",
                   {{{0.000, 0.000}, {-9.922, 1.984}, {-11.410, -4.961}, {-16.867, -3.969}, {-21.332, -26.292}, {-3.473, -29.765}, {-5.953, -42.663}, {-19.843, -39.687}, {-18.851, -35.222}, {-44.647, -29.765}, {-44.151, -28.277}, {-50.104, -26.788}, {-48.616, -19.347}, {-33.734, -22.324}, {-29.269, -1.984}, {-32.741, -0.992}, {-31.749, 3.969}, {-27.285, 3.473}, {-26.292, 7.937}, {-20.835, 6.945}, {-16.371, 29.765}, {-4.465, 27.285}, {-7.441, 11.906}, {1.984, 9.922}},
                    {{-15.379, 2.976}, {-9.922, 1.984}, {-9.426, 4.465}, {-14.882, 5.457}}}});
    // The building over Sydney (-33.9063835,151.2387747) whose roof had ears
    // forced on CI's macOS alone (run 53111160791): two courtyards, in
    // metres east and north of its first point.
    set.push_back({"Sydney's building of two courtyards macOS forced ears on",
                   {{{0, 0}, {-8.4574958159467801, -56.995996281129351}, {-29.62275726209803, -56.995996281129351}, {-20.320372742488509, 3.4693325648268569}, {-79.794634427820739, 12.390479273157666}, {-70.873495175020906, 73.84749559919527}, {52.039978974665701, 55.509473259012339}, {42.623220874488098, -6.443042828929606}},
                    {{8.9211392527998346, 43.118937684961622}, {5.4518073211554539, 20.816014420638851}, {24.780942368888429, 17.842295278619531}, {25.276561216266195, 19.824774603014532}, {26.763417758399502, 19.824774603014532}, {30.232749690043882, 42.127695537121497}, {28.745893147910575, 42.623316598385941}, {28.250274300532809, 40.14521155466781}},
                    {{-56.500548601065617, 51.048878588434548}, {-54.022454364176774, 50.553257088178327}, {-56.99616744844338, 31.719659244585614}, {-59.474261685332223, 32.215279762449427}, {-59.969880532709993, 30.23279784918941}, {-56.99616744844338, 29.737177435734452}, {-57.49178629582115, 27.754696041354805}, {-56.004929753687847, 27.259075756828963}, {-56.004929753687847, 29.737177435734452}, {-18.833516200355206, 23.789734493637127}, {-18.833516200355206, 26.267835266083921}, {-16.355421963466362, 26.267835266083921}, {-12.886090031821983, 49.066392740859044}, {-15.364184268710826, 49.066392740859044}, {-15.859803116088594, 46.588286014734592}, {-52.535597822043464, 52.040121668044605}, {-52.039978974665701, 54.022608136536405}, {-53.526835516799004, 54.518229817926169}, {-54.022454364176774, 52.040121668044605}, {-56.500548601065617, 52.535743245816491}}}});
    set.push_back({"a hole whose rightmost point is level with a vertex",
                   {{{0, 0}, {10, 0}, {10, 5}, {12, 5}, {12, 10}, {0, 10}},
                    {{2, 4}, {2, 6}, {6, 5}}}});
    std::size_t walked = 0;
    for (const auto& [name, rings] : set) {
        double expected = std::abs(world::signed_area(rings[0]));
        for (std::size_t h = 1; h < rings.size(); ++h) {
            expected -= std::abs(world::signed_area(rings[h]));
        }
        for (const bool jitter : {false, true}) {
        for (const bool flip : {false, true}) {
            for (std::size_t start = 0; start < rings[0].size(); ++start) {
                std::vector<Ring2> turned = rings;
                std::rotate(turned[0].begin(),
                            turned[0].begin() + static_cast<std::ptrdiff_t>(start),
                            turned[0].end());
                if (flip) {
                    for (Ring2& r : turned) {
                        std::reverse(r.begin(), r.end());
                    }
                }
                // And moved by a fraction of a nanometre, as another platform's
                // rounding - a fused multiply-add, another libm - moves it:
                // each vertex its own way, the same every run.
                if (jitter) {
                    std::uint64_t seed = 0x9e3779b97f4a7c15ull + start;
                    for (Ring2& r : turned) {
                        for (auto& p : r) {
                            for (double& v : p) {
                                seed = seed * 6364136223846793005ull + 1442695040888963407ull;
                                v += (static_cast<double>(seed >> 40) / 16777216.0 - 0.5) * 1e-10 *
                                     std::max(1.0, std::abs(v));
                            }
                        }
                    }
                }
                const world::Triangulated t = world::triangulate(turned);
                Ring2 points;
                for (const Ring2& r : turned) {
                    points.insert(points.end(), r.begin(), r.end());
                }
                bool anticlockwise = false;
                const double area = area_of_triangles(points, t.triangles, anticlockwise);
                const std::string at = name + (flip ? ", wound the other way" : "") +
                                       (jitter ? ", moved a fraction of a nanometre" : "") +
                                       ", from vertex " + std::to_string(start);
                check(t.forced == 0, at + ": no ear forced");
                check(anticlockwise, at + ": every triangle anticlockwise");
                check(std::abs(area - expected) < 1e-9 * expected,
                      at + ": the triangles' area is the polygon's, " + std::to_string(area) +
                          " against " + std::to_string(expected));
                ++walked;
            }
        }
        }
    }
    std::size_t expected_walk = 0;
    for (const auto& [name, rings] : set) {
        expected_walk += 4 * rings[0].size();
    }
    check(walked == expected_walk, "every start of every polygon, both ways, moved and not, walked: " +
                                       std::to_string(walked));
}

GLIDESLOPE_TEST(a_buildings_walls_face_out_of_it_and_its_roof_stands_its_height_above_its_lowest_ground) {
    // A square building with a courtyard, on ground that rises to the east.
    const double lat0 = -33.87;
    const double lon0 = 151.20;
    const double d = 0.0005; // about 46 m east-west, 55 m north-south
    world::TileFootprints tile;
    world::Footprint b;
    b.rings = {{{lat0, lon0}, {lat0, lon0 + d}, {lat0 + d, lon0 + d}, {lat0 + d, lon0}},
               {{lat0 + d / 4, lon0 + d / 4},
                {lat0 + 3 * d / 4, lon0 + d / 4},
                {lat0 + 3 * d / 4, lon0 + 3 * d / 4},
                {lat0 + d / 4, lon0 + 3 * d / 4}}};
    b.height_m = 30.0;
    tile.footprints.push_back(b);
    world::Footprint raised = b;
    raised.rings.resize(1);
    raised.height_m = 50.0;
    raised.min_height_m = 20.0;
    tile.footprints.push_back(raised);
    const auto ground = [&](double lat, double lon) {
        (void)lat;
        return 10.0 + (lon - lon0) * 20000.0; // 10 m on its west side, 20 m on its east
    };
    const world::Geodetic origin{lat0 + d / 2, lon0 + d / 2, 0.0};
    const gfx::BuildingMesh m = gfx::building_mesh(tile, ground, origin);
    check(m.buildings == 2 && m.forced == 0, "both made, no ear forced");
    check(m.mesh.normals.size() == m.mesh.vertices.size(), "a normal a vertex");
    // 8 roof points and 8 walls of 4 for the first; 4 and 4 of 4 the second.
    check(m.mesh.vertices.size() == 8 + 32 + 4 + 16, "its vertices: roofs and walls");
    check(m.mesh.indices.size() == 3 * (8 + 2 * 8) + 3 * (2 + 2 * 4),
          "its triangles: the courtyard roof's 8 and 2 a wall");
    // Heights: the local frame's up at the origin, good to the curvature over
    // 50 m, well under a centimetre.
    std::set<long> roofs;
    std::set<long> bottoms;
    std::size_t outward = 0;
    std::size_t walls = 0;
    for (std::size_t i = 0; i < m.mesh.vertices.size(); ++i) {
        const auto& p = m.mesh.vertices[i].position;
        const auto& n = m.mesh.normals[i];
        if (n[2] == 1.0f) {
            roofs.insert(std::lround(p[2] * 100));
        } else {
            bottoms.insert(std::lround(p[2] * 100));
        }
    }
    // Each wall quad: its normal points from the building's middle outward
    // for the exterior, and towards the courtyard's middle for the hole.
    for (std::size_t q = 0; q < m.mesh.vertices.size(); ++q) {
        const auto& n = m.mesh.normals[q];
        if (n[2] != 0.0f || q % 4 != 0) {
            continue;
        }
        ++walls;
        const auto& a = m.mesh.vertices[q].position;
        const auto& c = m.mesh.vertices[q + 2].position;
        const double mx = (static_cast<double>(a[0]) + static_cast<double>(c[0])) / 2;
        const double my = (static_cast<double>(a[1]) + static_cast<double>(c[1])) / 2;
        // The middle of the building and of its courtyard are the same point,
        // near the origin: out of the exterior is away from it, out of the
        // courtyard's walls towards it.
        const double along = mx * static_cast<double>(n[0]) + my * static_cast<double>(n[1]);
        const bool hole_wall = std::hypot(mx, my) < 20.0;
        if (hole_wall ? along < 0 : along > 0) {
            ++outward;
        }
    }
    check(walls == 8 + 4, "twelve walls looked at");
    check(outward == walls, "every wall faces out of the building: " + std::to_string(outward));
    // The roof 30 m above the lowest ground, 10 m; the raised part's 50 m.
    check(roofs.count(4000) == 1 && roofs.count(6000) == 1 && roofs.size() == 2,
          "the roofs stand their heights above the lowest ground beneath them");
    check(bottoms.count(800) == 1 && bottoms.count(3000) == 1,
          "walls go below the lowest ground, and a raised part's from its bottom");
}

GLIDESLOPE_TEST(the_buildings_archive_reads_the_newest_release_it_can_and_keeps_every_range_it_fetched) {
    std::map<std::tuple<unsigned, std::uint32_t, std::uint32_t>, Bytes> tiles;
    world::TileLayer layer;
    layer.name = "building";
    world::TileFeature f = square(100, 100, 200, 200);
    f.properties["height"] = 12.0;
    layer.features.push_back(f);
    tiles[{14, 15073, 9831}] = world::write_vector_tile({layer});
    const Made made = make_archive(tiles, 4);

    // A bucket: a listing of three releases, the newest not yet whole in it.
    const std::string bucket = "http://127.0.0.1:1";
    const std::string listing =
        "<ListBucketResult><CommonPrefixes><Prefix>tiles/2026-11-18.0/</Prefix></CommonPrefixes>"
        "<CommonPrefixes><Prefix>tiles/2027-01-14.0/</Prefix></CommonPrefixes>"
        "<CommonPrefixes><Prefix>tiles/2026-12-16.0/</Prefix></CommonPrefixes>"
        "<CommonPrefixes><Prefix>tiles/notes/</Prefix></CommonPrefixes></ListBucketResult>";
    check(world::newest_overture_release(listing) == "2027-01-14.0",
          "the newest release named is the latest by date");
    std::string serving = "2026-12-16.0";
    std::string listed_text = listing;
    int listed = 0;
    int asked = 0;
    bool offline = false;
    bool changed = false;
    std::set<std::string> if_matches;
    world::RangeFetch fetch = [&](const std::string& url, const world::Headers& headers) {
        glideslope::platform::HttpResponse r;
        if (offline) {
            throw glideslope::platform::HttpError("offline");
        }
        if (url == world::overture_releases_url(bucket)) {
            ++listed;
            r.status = 200;
            r.body = bytes_of(listed_text);
            return r;
        }
        if (url != world::overture_buildings_url(bucket, serving)) {
            r.status = 404;
            return r;
        }
        ++asked;
        std::uint64_t first = 0;
        std::uint64_t last = 0;
        for (const auto& [name, value] : headers) {
            if (name == "Range") {
                const std::size_t dash = value.find('-');
                first = std::stoull(value.substr(6, dash - 6));
                last = std::stoull(value.substr(dash + 1));
            }
            if (name == "If-Match") {
                if_matches.insert(value);
                if (value != (changed ? "\"b\"" : "\"a\"")) {
                    r.status = 412;
                    return r;
                }
            }
        }
        last = std::min<std::uint64_t>(last, made.bytes.size() - 1);
        r.status = 206;
        r.headers["etag"] = changed ? "\"b\"" : "\"a\"";
        r.headers["content-range"] = "bytes " + std::to_string(first) + "-" +
                                     std::to_string(last) + "/" +
                                     std::to_string(made.bytes.size());
        r.body = Bytes(made.bytes.begin() + static_cast<std::ptrdiff_t>(first),
                       made.bytes.begin() + static_cast<std::ptrdiff_t>(last + 1));
        return r;
    };
    const std::filesystem::path cache =
        std::filesystem::temp_directory_path() / "glideslope_buildings_archive_test";
    std::filesystem::remove_all(cache);
    auto now = std::chrono::system_clock::time_point(std::chrono::hours(500000));
    const auto clock = [&] { return now; };
    {
        world::BuildingArchive archive(cache, fetch, bucket, clock);
        const auto t = archive.tile(15073, 9831);
        check(t && t->footprints.size() == 1 && t->footprints[0].height_m == 12.0,
              "the tile's building is had");
        check(archive.release() == "2026-12-16.0",
              "the newest release whose archive answers is read");
        check(!archive.tile(15074, 9831), "a tile the archive has not is none");
        check(listed == 1, "the releases listed once");
        check(if_matches == std::set<std::string>{"\"a\""},
              "every range after the first asked If-Match its ETag");
    }
    const int fetched_before = asked;
    {
        // Offline, a day on: everything read before is read from the cache.
        offline = true;
        now += std::chrono::hours(30);
        world::BuildingArchive archive(cache, fetch, bucket, clock);
        const auto t = archive.tile(15073, 9831);
        check(t && t->footprints.size() == 1, "offline, the tile is read from the cache");
        check(asked == fetched_before && archive.ranges_fetched() == 0,
              "nothing fetched: every range was kept");
        offline = false;
    }
    {
        // Within the day, the listing is not asked again.
        const int listed_before = listed;
        world::BuildingArchive archive(cache, fetch, bucket, clock);
        check(archive.tile(15073, 9831).has_value() && listed == listed_before,
              "the release kept within a day is read without listing");
    }
    {
        // The archive changed under its ETag: what was kept of it is let go
        // and it is read anew.
        changed = true;
        for (const auto& e :
             std::filesystem::recursive_directory_iterator(cache / "buildings" / "2026-12-16.0")) {
            const std::string name = e.path().filename().string();
            if (e.is_regular_file() && name != "archive.txt" && name.rfind("0-", 0) != 0) {
                std::filesystem::remove(e.path());
            }
        }
        world::BuildingArchive archive(cache, fetch, bucket, clock);
        const auto t = archive.tile(15073, 9831);
        check(t && t->footprints.size() == 1, "a changed archive is read anew");
        check(if_matches.count("\"b\"") == 1, "its ranges asked If-Match the new ETag");
    }
    {
        // The release gone from the bucket while it is read (404), and a
        // newer one listed: the newer is read, once asked for again.
        world::BuildingArchive archive(cache, fetch, bucket, clock);
        check(archive.tile(15073, 9831).has_value(), "the release read before is read");
        for (const auto& e : std::filesystem::recursive_directory_iterator(cache)) {
            const std::string name = e.path().filename().string();
            if (e.is_regular_file() && name != "archive.txt" && name != "release.txt" &&
                name.rfind("0-", 0) != 0) {
                std::filesystem::remove(e.path());
            }
        }
        serving = "2027-02-10.0";
        listed_text = "<ListBucketResult><CommonPrefixes><Prefix>tiles/2027-02-10.0/</Prefix>"
                      "</CommonPrefixes></ListBucketResult>";
        const auto t = archive.tile(15073, 9831);
        check(t && t->footprints.size() == 1, "a release gone while it was read gives way to the next");
        check(archive.release() == "2027-02-10.0", "the newer release is the one read");
    }
    std::filesystem::remove_all(cache);
}

GLIDESLOPE_TEST(the_buildings_of_sydneys_centre_are_read_from_overtures_archive_and_every_roof_covers_its_footprint) {
    // **Overture's own archive**, live: the 36 tiles about Sydney's centre,
    // 12 by 12 km, into the downloads the tests keep between runs.
    const std::filesystem::path downloads(GLIDESLOPE_TEST_DOWNLOADS_DIR);
    world::BuildingArchive archive(downloads, world::http_range_fetch());
    const auto [cx, cy] = world::tile_holding(-33.8688, 151.2093, world::buildings_zoom);
    std::size_t tiles = 0;
    std::size_t buildings = 0;
    std::size_t heights = 0;
    std::size_t forced = 0;
    std::size_t covered = 0;
    std::size_t rings = 0;
    std::size_t holes = 0;
    for (std::uint32_t y = cy - 2; y <= cy + 3; ++y) {
        for (std::uint32_t x = cx - 2; x <= cx + 3; ++x) {
            std::optional<world::TileFootprints> t;
            try {
                t = archive.tile(x, y);
            } catch (const world::DemError& e) {
                if (!glideslope::test::network_required()) {
                    glideslope::test::skip(std::string("the archive could not be had: ") +
                                           e.what());
                }
                throw;
            }
            ++tiles;
            if (!t) {
                continue;
            }
            for (const world::Footprint& f : t->footprints) {
                ++buildings;
                if (f.height_m != world::unknown_height_m) {
                    ++heights;
                }
                // The footprint in metres east and north of its first point.
                const double lat0 = f.rings[0][0][0];
                const double lon0 = f.rings[0][0][1];
                const double east = 111'320.0 * std::cos(lat0 * std::numbers::pi / 180.0);
                std::vector<Ring2> plane;
                for (const auto& ring : f.rings) {
                    Ring2& r = plane.emplace_back();
                    for (const auto& p : ring) {
                        r.push_back({(p[1] - lon0) * east, (p[0] - lat0) * 111'320.0});
                    }
                }
                rings += plane.size();
                holes += plane.size() - 1;
                const world::Triangulated tri = world::triangulate(plane);
                if (tri.forced > 0) {
                    ++forced;
                    std::printf("forced: %zu ears of a footprint of %zu rings at %.7f,%.7f\n",
                                tri.forced, plane.size(), lat0, lon0);
                    continue;
                }
                double expected = std::abs(world::signed_area(plane[0]));
                for (std::size_t h = 1; h < plane.size(); ++h) {
                    expected -= std::abs(world::signed_area(plane[h]));
                }
                Ring2 points;
                for (const Ring2& r : plane) {
                    points.insert(points.end(), r.begin(), r.end());
                }
                bool anticlockwise = false;
                const double area = area_of_triangles(points, tri.triangles, anticlockwise);
                if (std::abs(area - expected) <= 1e-6 * std::max(1.0, expected)) {
                    ++covered;
                } else {
                    std::printf("uncovered: %.3f m2 of %.3f at %.7f,%.7f\n", area, expected, lat0,
                                lon0);
                }
            }
        }
    }
    std::printf("%s: %zu tiles, %zu buildings, %zu with a height or floors, %zu holes in %zu "
                "rings; %zu roofs covering their footprints, %zu forced\n",
                archive.release().c_str(), tiles, buildings, heights, holes, rings, covered,
                forced);
    check(tiles == 36, "the 36 tiles walked");
    check(buildings > 50000, "Sydney's centre has its buildings");
    check(covered + forced == buildings, "every building's roof looked at");
    check(forced == 0, "no roof's ear forced");
    check(covered == buildings, "every roof covers its footprint exactly");
}

GLIDESLOPE_TEST(every_tile_within_range_of_the_eye_is_asked_for_and_none_past_it_at_every_latitude) {
    // Eyes at the equator, over Sydney, at 60 degrees, over Longyearbyen at
    // 78, at 85, astride 180 degrees over Fiji, and on the ground at El Alto,
    // 4,100 m up: every tile of a square of 161 by 161 about the eye's is
    // asked its distance by hand, and those within range must be the ones
    // asked for, no more and no fewer.
    struct Eye {
        const char* name;
        world::Geodetic at;
        std::optional<double> ground;
        bool none;
    };
    const std::vector<Eye> eyes{
        {"the equator", {0.0, 0.0, 100.0}, 0.0, false},
        {"Sydney", {-33.8688, 151.2093, 320.0}, 0.0, false},
        {"60 degrees north", {60.0, 10.0, 50.0}, 0.0, false},
        {"Longyearbyen", {78.2232, 15.6267, 50.0}, 0.0, false},
        {"85 degrees north", {85.0, 0.0, 0.0}, 0.0, false},
        {"Fiji, astride 180 degrees", {-16.78, 179.999, 100.0}, 0.0, false},
        {"El Alto, its ground not yet known", {-16.5, -68.19, 4100.0}, std::nullopt, false},
        {"El Alto, on its ground", {-16.5, -68.19, 4100.0}, 4060.0, false},
        {"10 km over sea level", {-33.8688, 151.2093, 10000.0}, 0.0, true},
    };
    const std::uint32_t n = std::uint32_t{1} << world::buildings_zoom;
    std::size_t asked_in_all = 0;
    for (const Eye& eye : eyes) {
        const auto wanted = gfx::building_tiles_in_range(eye.at, eye.ground, 4000.0);
        std::set<gfx::BuildingTile> got;
        for (const auto& [d, t] : wanted) {
            got.insert(t);
        }
        check(got.size() == wanted.size(), std::string(eye.name) + ": no tile asked twice");
        check(std::is_sorted(wanted.begin(), wanted.end()), std::string(eye.name) + ": nearest first");
        const auto [cx, cy] = world::tile_holding(eye.at.latitude_deg, eye.at.longitude_deg,
                                                  world::buildings_zoom);
        const double above = eye.ground ? std::max(0.0, eye.at.height_m - *eye.ground) : 0.0;
        std::set<gfx::BuildingTile> expected;
        for (int dy = -80; dy <= 80; ++dy) {
            for (int dx = -80; dx <= 80; ++dx) {
                const long long y = static_cast<long long>(cy) + dy;
                if (y < 0 || y >= static_cast<long long>(n)) {
                    continue;
                }
                const auto x = static_cast<std::uint32_t>(
                    ((static_cast<long long>(cx) + dx) % n + n) % n);
                const gfx::BuildingTile t{x, static_cast<std::uint32_t>(y)};
                if (std::hypot(gfx::distance_to_building_tile(eye.at, t), above) <= 4000.0) {
                    expected.insert(t);
                }
            }
        }
        check(got == expected, std::string(eye.name) + ": " + std::to_string(got.size()) +
                                   " tiles asked for, " + std::to_string(expected.size()) +
                                   " within range");
        check(eye.none ? got.empty() : !got.empty(),
              std::string(eye.name) + (eye.none ? ": none asked for" : ": some asked for"));
        asked_in_all += got.size();
    }
    // Fiji's tiles on the far side of 180 degrees are among them.
    const auto fiji = gfx::building_tiles_in_range({-16.78, 179.999, 100.0}, 0.0, 4000.0);
    check(std::any_of(fiji.begin(), fiji.end(), [](const auto& w) { return w.second.first == 0; }),
          "over Fiji the tiles past 180 degrees are asked for");
    check(asked_in_all > 0, "tiles were asked for");
}
