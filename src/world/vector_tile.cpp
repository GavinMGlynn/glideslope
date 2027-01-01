#include "world/vector_tile.hpp"

#include <algorithm>
#include <bit>
#include <cstring>
#include <utility>

namespace glideslope::world {

namespace {

// Protocol buffer wire types.
constexpr unsigned varint_wire = 0;
constexpr unsigned fixed64_wire = 1;
constexpr unsigned bytes_wire = 2;
constexpr unsigned fixed32_wire = 5;

class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> b) : b_(b) {}

    bool done() const {
        return at_ == b_.size();
    }
    std::uint64_t varint() {
        std::uint64_t v = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            if (at_ == b_.size()) {
                throw VectorTileError("a vector tile is cut short in a number");
            }
            const std::uint8_t c = b_[at_++];
            v |= std::uint64_t{c & 0x7fu} << shift;
            if ((c & 0x80u) == 0) {
                return v;
            }
        }
        throw VectorTileError("a vector tile has a number longer than 64 bits");
    }
    std::span<const std::uint8_t> take(std::uint64_t n) {
        if (n > b_.size() - at_) {
            throw VectorTileError("a vector tile is cut short in a field");
        }
        const auto out = b_.subspan(at_, static_cast<std::size_t>(n));
        at_ += static_cast<std::size_t>(n);
        return out;
    }
    // The next field's number and wire type.
    std::pair<std::uint64_t, unsigned> key() {
        const std::uint64_t k = varint();
        return {k >> 3, static_cast<unsigned>(k & 7)};
    }
    // A field of a kind not read, passed over.
    void skip(unsigned wire) {
        switch (wire) {
        case varint_wire:
            varint();
            return;
        case fixed64_wire:
            take(8);
            return;
        case bytes_wire:
            take(varint());
            return;
        case fixed32_wire:
            take(4);
            return;
        default:
            throw VectorTileError("a vector tile has a field of wire type " +
                                  std::to_string(wire) + ", which protocol buffers have not");
        }
    }

private:
    std::span<const std::uint8_t> b_;
    std::size_t at_ = 0;
};

std::int64_t unzigzag(std::uint64_t v) {
    return static_cast<std::int64_t>(v >> 1) ^ -static_cast<std::int64_t>(v & 1);
}

std::uint64_t zigzag(std::int64_t v) {
    return (static_cast<std::uint64_t>(v) << 1) ^ static_cast<std::uint64_t>(v >> 63);
}

std::vector<std::uint32_t> packed(std::span<const std::uint8_t> b) {
    Reader r(b);
    std::vector<std::uint32_t> out;
    while (!r.done()) {
        const std::uint64_t v = r.varint();
        if (v > 0xffffffffu) {
            throw VectorTileError("a vector tile's packed field holds a number past 32 bits");
        }
        out.push_back(static_cast<std::uint32_t>(v));
    }
    return out;
}

TileValue read_value(std::span<const std::uint8_t> b) {
    Reader r(b);
    std::optional<TileValue> value;
    while (!r.done()) {
        const auto [field, wire] = r.key();
        if (field == 1 && wire == bytes_wire) {
            const auto s = r.take(r.varint());
            value = std::string(s.begin(), s.end());
        } else if (field == 2 && wire == fixed32_wire) {
            const auto s = r.take(4);
            std::uint32_t bits = 0;
            for (std::size_t i = 0; i < 4; ++i) {
                bits |= std::uint32_t{s[i]} << (8 * i);
            }
            value = static_cast<double>(std::bit_cast<float>(bits));
        } else if (field == 3 && wire == fixed64_wire) {
            const auto s = r.take(8);
            std::uint64_t bits = 0;
            for (std::size_t i = 0; i < 8; ++i) {
                bits |= std::uint64_t{s[i]} << (8 * i);
            }
            value = std::bit_cast<double>(bits);
        } else if (field == 4 && wire == varint_wire) {
            value = static_cast<std::int64_t>(r.varint());
        } else if (field == 5 && wire == varint_wire) {
            const std::uint64_t v = r.varint();
            value = v > static_cast<std::uint64_t>(INT64_MAX) ? TileValue(static_cast<double>(v))
                                                              : TileValue(static_cast<std::int64_t>(v));
        } else if (field == 6 && wire == varint_wire) {
            value = unzigzag(r.varint());
        } else if (field == 7 && wire == varint_wire) {
            value = r.varint() != 0;
        } else {
            r.skip(wire);
        }
    }
    if (!value) {
        throw VectorTileError("a vector tile has a value with nothing in it");
    }
    return *value;
}

std::vector<TilePolygon> read_polygons(const std::vector<std::uint32_t>& geometry) {
    std::vector<TilePolygon> polygons;
    TileRing ring;
    std::int64_t x = 0;
    std::int64_t y = 0;
    std::size_t i = 0;
    while (i < geometry.size()) {
        const std::uint32_t command = geometry[i] & 7;
        const std::uint32_t count = geometry[i] >> 3;
        ++i;
        if (command == 1 || command == 2) { // MoveTo, LineTo
            if (command == 1 && (count != 1 || !ring.empty())) {
                throw VectorTileError("a vector tile's polygon moves without closing its ring");
            }
            if (command == 2 && ring.empty()) {
                throw VectorTileError("a vector tile's polygon draws a line before it moves");
            }
            if (count > (geometry.size() - i) / 2) {
                throw VectorTileError("a vector tile's geometry command runs past its parameters");
            }
            for (std::uint32_t k = 0; k < count; ++k) {
                x += unzigzag(geometry[i++]);
                y += unzigzag(geometry[i++]);
                ring.push_back({x, y});
            }
        } else if (command == 7) { // ClosePath
            if (count != 1 || ring.size() < 3) {
                throw VectorTileError("a vector tile's polygon ring has fewer than three points");
            }
            const double area = ring_area(ring);
            if (area > 0) {
                polygons.push_back({{std::move(ring)}});
            } else if (area < 0) {
                if (polygons.empty()) {
                    throw VectorTileError("a vector tile's polygon begins with a hole");
                }
                polygons.back().rings.push_back(std::move(ring));
            }
            // A ring of no area is nothing to draw, and no hole in anything.
            ring.clear();
        } else {
            throw VectorTileError("a vector tile's geometry has command " +
                                  std::to_string(command) + ", which the spec has not");
        }
    }
    if (!ring.empty()) {
        throw VectorTileError("a vector tile's polygon ring is not closed");
    }
    return polygons;
}

TileLayer read_layer(std::span<const std::uint8_t> b) {
    Reader r(b);
    TileLayer layer;
    std::vector<std::string> keys;
    std::vector<TileValue> values;
    std::vector<std::span<const std::uint8_t>> features;
    while (!r.done()) {
        const auto [field, wire] = r.key();
        if (field == 1 && wire == bytes_wire) {
            const auto s = r.take(r.varint());
            layer.name.assign(s.begin(), s.end());
        } else if (field == 2 && wire == bytes_wire) {
            features.push_back(r.take(r.varint()));
        } else if (field == 3 && wire == bytes_wire) {
            const auto s = r.take(r.varint());
            keys.emplace_back(s.begin(), s.end());
        } else if (field == 4 && wire == bytes_wire) {
            values.push_back(read_value(r.take(r.varint())));
        } else if (field == 5 && wire == varint_wire) {
            const std::uint64_t extent = r.varint();
            if (extent == 0 || extent > 0xffffffffu) {
                throw VectorTileError("a vector tile's layer has an extent of " +
                                      std::to_string(extent));
            }
            layer.extent = static_cast<std::uint32_t>(extent);
        } else {
            r.skip(wire);
        }
    }
    // Features after keys and values, whichever order the layer gave them in.
    for (const auto f : features) {
        Reader fr(f);
        TileFeature feature;
        std::vector<std::uint32_t> tags;
        std::vector<std::uint32_t> geometry;
        while (!fr.done()) {
            const auto [field, wire] = fr.key();
            if (field == 2 && wire == bytes_wire) {
                tags = packed(fr.take(fr.varint()));
            } else if (field == 3 && wire == varint_wire) {
                const std::uint64_t type = fr.varint();
                feature.type = type <= 3 ? static_cast<TileGeometry>(type) : TileGeometry::unknown;
            } else if (field == 4 && wire == bytes_wire) {
                geometry = packed(fr.take(fr.varint()));
            } else {
                fr.skip(wire);
            }
        }
        if (tags.size() % 2 != 0) {
            throw VectorTileError("a vector tile's feature has a key without its value");
        }
        for (std::size_t i = 0; i < tags.size(); i += 2) {
            if (tags[i] >= keys.size() || tags[i + 1] >= values.size()) {
                throw VectorTileError("a vector tile's feature names a key or value its layer has not");
            }
            feature.properties[keys[tags[i]]] = values[tags[i + 1]];
        }
        if (feature.type == TileGeometry::polygon) {
            feature.polygons = read_polygons(geometry);
        }
        layer.features.push_back(std::move(feature));
    }
    return layer;
}

// Protocol buffer writing, for the tests' tiles.
void put_varint(std::vector<std::uint8_t>& out, std::uint64_t v) {
    while (v >= 0x80) {
        out.push_back(static_cast<std::uint8_t>((v & 0x7f) | 0x80));
        v >>= 7;
    }
    out.push_back(static_cast<std::uint8_t>(v));
}

void put_key(std::vector<std::uint8_t>& out, std::uint64_t field, unsigned wire) {
    put_varint(out, (field << 3) | wire);
}

void put_bytes(std::vector<std::uint8_t>& out, std::uint64_t field,
               std::span<const std::uint8_t> bytes) {
    put_key(out, field, bytes_wire);
    put_varint(out, bytes.size());
    out.insert(out.end(), bytes.begin(), bytes.end());
}

void put_string(std::vector<std::uint8_t>& out, std::uint64_t field, const std::string& s) {
    put_bytes(out, field,
              std::span(reinterpret_cast<const std::uint8_t*>(s.data()), s.size()));
}

std::vector<std::uint8_t> packed_bytes(const std::vector<std::uint32_t>& values) {
    std::vector<std::uint8_t> out;
    for (const std::uint32_t v : values) {
        put_varint(out, v);
    }
    return out;
}

std::vector<std::uint8_t> value_bytes(const TileValue& value) {
    std::vector<std::uint8_t> out;
    if (const auto* s = std::get_if<std::string>(&value)) {
        put_string(out, 1, *s);
    } else if (const auto* d = std::get_if<double>(&value)) {
        put_key(out, 3, fixed64_wire);
        const auto bits = std::bit_cast<std::uint64_t>(*d);
        for (int i = 0; i < 8; ++i) {
            out.push_back(static_cast<std::uint8_t>(bits >> (8 * i)));
        }
    } else if (const auto* n = std::get_if<std::int64_t>(&value)) {
        put_key(out, 6, varint_wire);
        put_varint(out, zigzag(*n));
    } else {
        put_key(out, 7, varint_wire);
        put_varint(out, std::get<bool>(value) ? 1 : 0);
    }
    return out;
}

std::uint32_t command(std::uint32_t id, std::size_t count) {
    return id | static_cast<std::uint32_t>(count << 3);
}

std::uint32_t zz(std::int64_t v) {
    return static_cast<std::uint32_t>(zigzag(v));
}

} // namespace

double ring_area(const TileRing& ring) {
    double twice = 0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const TilePoint& p = ring[i];
        const TilePoint& q = ring[(i + 1) % ring.size()];
        twice += static_cast<double>(p[0]) * static_cast<double>(q[1]) -
                 static_cast<double>(q[0]) * static_cast<double>(p[1]);
    }
    return twice / 2;
}

std::vector<TileLayer> read_vector_tile(std::span<const std::uint8_t> bytes,
                                        const std::vector<std::string>& wanted) {
    Reader r(bytes);
    std::vector<TileLayer> layers;
    while (!r.done()) {
        const auto [field, wire] = r.key();
        if (field == 3 && wire == bytes_wire) {
            const auto b = r.take(r.varint());
            // The layer's name is read before its features are: a layer not
            // wanted is not decoded.
            if (!wanted.empty()) {
                Reader nr(b);
                std::string name;
                while (!nr.done()) {
                    const auto [f, w] = nr.key();
                    if (f == 1 && w == bytes_wire) {
                        const auto s = nr.take(nr.varint());
                        name.assign(s.begin(), s.end());
                        break;
                    }
                    nr.skip(w);
                }
                if (std::find(wanted.begin(), wanted.end(), name) == wanted.end()) {
                    continue;
                }
            }
            layers.push_back(read_layer(b));
        } else {
            r.skip(wire);
        }
    }
    return layers;
}

std::vector<std::uint8_t> write_vector_tile(const std::vector<TileLayer>& layers) {
    std::vector<std::uint8_t> tile;
    for (const TileLayer& layer : layers) {
        std::vector<std::uint8_t> l;
        put_key(l, 15, varint_wire);
        put_varint(l, 2);
        put_string(l, 1, layer.name);
        std::vector<std::string> keys;
        std::vector<std::vector<std::uint8_t>> values;
        const auto index = [](auto& list, const auto& item) {
            const auto at = std::find(list.begin(), list.end(), item);
            if (at != list.end()) {
                return static_cast<std::uint32_t>(at - list.begin());
            }
            list.push_back(item);
            return static_cast<std::uint32_t>(list.size() - 1);
        };
        for (const TileFeature& feature : layer.features) {
            std::vector<std::uint32_t> tags;
            for (const auto& [key, value] : feature.properties) {
                tags.push_back(index(keys, key));
                tags.push_back(index(values, value_bytes(value)));
            }
            std::vector<std::uint32_t> geometry;
            std::int64_t x = 0;
            std::int64_t y = 0;
            for (const TilePolygon& polygon : feature.polygons) {
                for (const TileRing& ring : polygon.rings) {
                    geometry.push_back(command(1, 1));
                    geometry.push_back(zz(ring[0][0] - x));
                    geometry.push_back(zz(ring[0][1] - y));
                    x = ring[0][0];
                    y = ring[0][1];
                    geometry.push_back(command(2, ring.size() - 1));
                    for (std::size_t i = 1; i < ring.size(); ++i) {
                        geometry.push_back(zz(ring[i][0] - x));
                        geometry.push_back(zz(ring[i][1] - y));
                        x = ring[i][0];
                        y = ring[i][1];
                    }
                    geometry.push_back(command(7, 1));
                }
            }
            std::vector<std::uint8_t> f;
            put_bytes(f, 2, packed_bytes(tags));
            put_key(f, 3, varint_wire);
            put_varint(f, static_cast<std::uint64_t>(feature.type));
            put_bytes(f, 4, packed_bytes(geometry));
            put_bytes(l, 2, f);
        }
        for (const std::string& key : keys) {
            put_string(l, 3, key);
        }
        for (const std::vector<std::uint8_t>& value : values) {
            put_bytes(l, 4, value);
        }
        put_key(l, 5, varint_wire);
        put_varint(l, layer.extent);
        put_bytes(tile, 3, l);
    }
    return tile;
}

std::optional<double> number_of(const TileFeature& feature, const std::string& key) {
    const auto at = feature.properties.find(key);
    if (at == feature.properties.end()) {
        return std::nullopt;
    }
    if (const auto* d = std::get_if<double>(&at->second)) {
        return *d;
    }
    if (const auto* n = std::get_if<std::int64_t>(&at->second)) {
        return static_cast<double>(*n);
    }
    return std::nullopt;
}

std::optional<bool> truth_of(const TileFeature& feature, const std::string& key) {
    const auto at = feature.properties.find(key);
    if (at == feature.properties.end()) {
        return std::nullopt;
    }
    if (const auto* b = std::get_if<bool>(&at->second)) {
        return *b;
    }
    return std::nullopt;
}

} // namespace glideslope::world
