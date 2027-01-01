#include "world/buildings.hpp"

#include "platform/paths.hpp"
#include "world/byte_source.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <ctime>
#include <fstream>
#include <numbers>
#include <sstream>
#include <utility>

namespace glideslope::world {

namespace {

using Point = std::array<double, 2>;
using Ring = std::vector<Point>;

// A ring cut to the square [0, extent] on both axes (Sutherland and Hodgman):
// what of it lies outside is gone, and its edges along the square's sides
// are the cut. Empty if nothing of it is inside.
Ring clip_to_square(const Ring& ring, double extent) {
    Ring out = ring;
    // Each side as (axis, bound, whether inside is below it).
    const std::array<std::tuple<int, double, bool>, 4> sides{
        {{0, 0.0, false}, {0, extent, true}, {1, 0.0, false}, {1, extent, true}}};
    for (const auto& [axis, bound, below] : sides) {
        if (out.empty()) {
            break;
        }
        const auto inside = [&](const Point& p) {
            const double v = p[static_cast<std::size_t>(axis)];
            return below ? v <= bound : v >= bound;
        };
        Ring next;
        for (std::size_t i = 0; i < out.size(); ++i) {
            const Point& p = out[i];
            const Point& q = out[(i + 1) % out.size()];
            const bool p_in = inside(p);
            const bool q_in = inside(q);
            if (p_in) {
                next.push_back(p);
            }
            if (p_in != q_in) {
                const auto a = static_cast<std::size_t>(axis);
                const double t = (bound - p[a]) / (q[a] - p[a]);
                Point cut{p[0] + t * (q[0] - p[0]), p[1] + t * (q[1] - p[1])};
                cut[a] = bound;
                next.push_back(cut);
            }
        }
        out = std::move(next);
    }
    return out;
}

// **Which way b lies from the line o to a**, anticlockwise positive - and 0
// where it is within a part in a billion of the two lengths' product, so
// that every platform reckons a point in line alike. Exactly, a point in
// line on one compiler's arithmetic was a hair to one side on another's -
// a multiply-add fused, another libm's cosine in the roof's plane - and an
// ear forced there alone: on CI's macOS, three ears of one building over
// Sydney that Linux cut true.
double cross(const Point& o, const Point& a, const Point& b) {
    const double ax = a[0] - o[0];
    const double ay = a[1] - o[1];
    const double bx = b[0] - o[0];
    const double by = b[1] - o[1];
    const double c = ax * by - ay * bx;
    return std::abs(c) <= 1e-9 * std::hypot(ax, ay) * std::hypot(bx, by) ? 0.0 : c;
}

// **Two points in one place**, to a part in a billion of where they are (and
// a billionth of a metre near the origin): a point a footprint repeats, or a
// bridge doubles, is the same point on every platform.
bool same(const Point& a, const Point& b) {
    const double tolerance =
        1e-9 * std::max({1.0, std::abs(a[0]), std::abs(a[1]), std::abs(b[0]), std::abs(b[1])});
    return std::abs(a[0] - b[0]) <= tolerance && std::abs(a[1] - b[1]) <= tolerance;
}

// Whether p is in triangle abc, anticlockwise, or on its edges.
bool in_triangle(const Point& a, const Point& b, const Point& c, const Point& p) {
    return cross(a, b, p) >= 0 && cross(b, c, p) >= 0 && cross(c, a, p) >= 0;
}

// A ring's points, by their index counted through every ring, with repeated
// points and points on a straight line between their neighbours left out.
std::vector<std::uint32_t> cleaned(const std::vector<Point>& points, std::uint32_t first,
                                   std::uint32_t count) {
    std::vector<std::uint32_t> ring;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (!ring.empty() && same(points[ring.back()], points[first + i])) {
            continue;
        }
        ring.push_back(first + i);
    }
    while (ring.size() > 1 && same(points[ring.front()], points[ring.back()])) {
        ring.pop_back();
    }
    bool changed = true;
    while (changed && ring.size() >= 3) {
        changed = false;
        for (std::size_t i = 0; i < ring.size() && ring.size() >= 3; ++i) {
            const Point& a = points[ring[(i + ring.size() - 1) % ring.size()]];
            const Point& b = points[ring[i]];
            const Point& c = points[ring[(i + 1) % ring.size()]];
            if (cross(a, b, c) == 0) {
                ring.erase(ring.begin() + static_cast<std::ptrdiff_t>(i));
                changed = true;
                break;
            }
        }
    }
    return ring;
}

double area_of(const std::vector<Point>& points, const std::vector<std::uint32_t>& ring) {
    double twice = 0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const Point& p = points[ring[i]];
        const Point& q = points[ring[(i + 1) % ring.size()]];
        twice += p[0] * q[1] - q[0] * p[1];
    }
    return twice / 2;
}

// Whether the way from polygon[i] towards b leaves it into the polygon: b is
// within the angle the polygon's inside makes at polygon[i]. A vertex a bridge
// has doubled is in the polygon twice, and only one of the two faces a given
// hole; a bridge from the other crosses an edge.
bool inside_at(const std::vector<Point>& points, const std::vector<std::uint32_t>& polygon,
               std::size_t i, const Point& b) {
    const Point& a = points[polygon[i]];
    const Point& prev = points[polygon[(i + polygon.size() - 1) % polygon.size()]];
    const Point& next = points[polygon[(i + 1) % polygon.size()]];
    if (cross(prev, a, next) >= 0) { // convex: between the way out and the way in
        return cross(a, next, b) >= 0 && cross(a, b, prev) >= 0;
    }
    return cross(a, prev, b) <= 0 || cross(a, b, next) <= 0; // reflex: not in the notch
}

// A hole joined into the polygon by a bridge from its rightmost vertex to a
// vertex of the polygon it can see (Eberly, "Triangulation by Ear
// Clipping", section 3). False if no edge of the polygon is to its right:
// a hole outside the polygon, left out.
bool bridge(const std::vector<Point>& points, std::vector<std::uint32_t>& polygon,
            const std::vector<std::uint32_t>& hole) {
    const auto splice = [&](std::size_t p_at, std::size_t m_at) {
        // ... p, m, the hole on from m and round to it, m again, p again, ...
        std::vector<std::uint32_t> spliced(
            polygon.begin(), polygon.begin() + static_cast<std::ptrdiff_t>(p_at) + 1);
        for (std::size_t k = 0; k <= hole.size(); ++k) {
            spliced.push_back(hole[(m_at + k) % hole.size()]);
        }
        spliced.push_back(polygon[p_at]);
        spliced.insert(spliced.end(), polygon.begin() + static_cast<std::ptrdiff_t>(p_at) + 1,
                       polygon.end());
        polygon = std::move(spliced);
    };
    // **A hole touching the polygon at a vertex is joined there**, by a bridge
    // of no length: one to anywhere else would cross what it touches.
    for (std::size_t k = 0; k < hole.size(); ++k) {
        const Point& h = points[hole[k]];
        const Point& along = points[hole[(k + 1) % hole.size()]];
        for (std::size_t i = 0; i < polygon.size(); ++i) {
            if (same(points[polygon[i]], h) && inside_at(points, polygon, i, along)) {
                splice(i, k);
                return true;
            }
        }
    }
    std::size_t m_at = 0;
    for (std::size_t i = 1; i < hole.size(); ++i) {
        if (points[hole[i]][0] > points[hole[m_at]][0]) {
            m_at = i;
        }
    }
    const Point m = points[hole[m_at]];
    // The nearest edge the ray from m towards +x meets, and where.
    double nearest = std::numeric_limits<double>::infinity();
    std::size_t edge = polygon.size();
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const Point& a = points[polygon[i]];
        const Point& b = points[polygon[(i + 1) % polygon.size()]];
        if ((a[1] > m[1]) == (b[1] > m[1]) && a[1] != m[1] && b[1] != m[1]) {
            continue;
        }
        if (a[1] == b[1]) {
            if (a[1] != m[1]) {
                continue;
            }
            const double x = std::min(a[0], b[0]);
            if (x >= m[0] && x < nearest) {
                nearest = x;
                edge = i;
            }
            continue;
        }
        const double x = a[0] + (m[1] - a[1]) * (b[0] - a[0]) / (b[1] - a[1]);
        if (x >= m[0] && x < nearest) {
            nearest = x;
            edge = i;
        }
    }
    if (edge == polygon.size()) {
        return false;
    }
    const Point hit{nearest, m[1]};
    const std::size_t a_at = edge;
    const std::size_t b_at = (edge + 1) % polygon.size();
    std::size_t p_at = points[polygon[a_at]][0] >= points[polygon[b_at]][0] ? a_at : b_at;
    if (same(points[polygon[a_at]], hit)) {
        p_at = a_at;
    } else if (same(points[polygon[b_at]], hit)) {
        p_at = b_at;
    } else {
        // A vertex inside triangle (m, hit, p) would hide p from m: the one
        // of them nearest the ray's direction is seen instead.
        const Point p = points[polygon[p_at]];
        double best_tan = std::numeric_limits<double>::infinity();
        double best_d = std::numeric_limits<double>::infinity();
        const bool up = p[1] > m[1];
        for (std::size_t i = 0; i < polygon.size(); ++i) {
            if (i == p_at) {
                continue;
            }
            const Point& v = points[polygon[i]];
            const bool inside = up ? in_triangle(m, hit, p, v) : in_triangle(m, p, hit, v);
            if (!inside || same(v, m) || v[0] <= m[0] || !inside_at(points, polygon, i, m)) {
                continue;
            }
            const double t = std::abs(v[1] - m[1]) / (v[0] - m[0]);
            const double d = (v[0] - m[0]) * (v[0] - m[0]) + (v[1] - m[1]) * (v[1] - m[1]);
            if (t < best_tan || (t == best_tan && d < best_d)) {
                best_tan = t;
                best_d = d;
                p_at = i;
            }
        }
    }
    splice(p_at, m_at);
    return true;
}

} // namespace

double signed_area(const std::vector<std::array<double, 2>>& ring) {
    double twice = 0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const Point& p = ring[i];
        const Point& q = ring[(i + 1) % ring.size()];
        twice += p[0] * q[1] - q[0] * p[1];
    }
    return twice / 2;
}

Triangulated triangulate(const std::vector<std::vector<std::array<double, 2>>>& rings) {
    Triangulated out;
    if (rings.empty()) {
        return out;
    }
    std::vector<Point> points;
    std::vector<std::vector<std::uint32_t>> cleaned_rings;
    for (const auto& ring : rings) {
        const auto first = static_cast<std::uint32_t>(points.size());
        points.insert(points.end(), ring.begin(), ring.end());
        cleaned_rings.push_back(cleaned(points, first, static_cast<std::uint32_t>(ring.size())));
    }
    std::vector<std::uint32_t> polygon = cleaned_rings[0];
    if (polygon.size() < 3) {
        return out;
    }
    if (area_of(points, polygon) < 0) {
        std::reverse(polygon.begin(), polygon.end());
    }
    std::vector<std::vector<std::uint32_t>> holes;
    for (std::size_t i = 1; i < cleaned_rings.size(); ++i) {
        std::vector<std::uint32_t> hole = cleaned_rings[i];
        if (hole.size() < 3) {
            continue;
        }
        if (area_of(points, hole) > 0) {
            std::reverse(hole.begin(), hole.end());
        }
        holes.push_back(std::move(hole));
    }
    // Rightmost hole first, so each bridge is made before a hole to its left
    // could cross it.
    const auto right = [&](const std::vector<std::uint32_t>& h) {
        double x = -std::numeric_limits<double>::infinity();
        for (const std::uint32_t i : h) {
            x = std::max(x, points[i][0]);
        }
        return x;
    };
    std::sort(holes.begin(), holes.end(),
              [&](const auto& a, const auto& b) { return right(a) > right(b); });
    for (const auto& hole : holes) {
        bridge(points, polygon, hole);
    }

    // Ear clipping on a ring linked both ways.
    const std::size_t n = polygon.size();
    std::vector<std::size_t> prev(n);
    std::vector<std::size_t> next(n);
    for (std::size_t i = 0; i < n; ++i) {
        prev[i] = (i + n - 1) % n;
        next[i] = (i + 1) % n;
    }
    const auto at = [&](std::size_t i) -> const Point& { return points[polygon[i]]; };
    const auto is_ear = [&](std::size_t i) {
        const Point& a = at(prev[i]);
        const Point& b = at(i);
        const Point& c = at(next[i]);
        const double turn = cross(a, b, c);
        // **A vertex in line with its neighbours is cut with no triangle**:
        // straight through, or doubling back along a bridge, it encloses
        // nothing. Bridges from holes level with each other lie along one
        // line, and their vertices are never true ears.
        if (turn == 0) {
            return true;
        }
        if (turn < 0) {
            return false;
        }
        for (std::size_t j = next[next[i]]; j != prev[i]; j = next[j]) {
            const Point& p = at(j);
            if (same(p, a) || same(p, b) || same(p, c)) {
                continue;
            }
            // Only a reflex vertex can be inside a convex corner's triangle
            // without an edge crossing it first.
            if (cross(at(prev[j]), p, at(next[j])) > 0) {
                continue;
            }
            if (in_triangle(a, b, c, p)) {
                return false;
            }
        }
        return true;
    };
    std::size_t left = n;
    std::size_t i = 0;
    std::size_t tried = 0;
    while (left > 3) {
        if (is_ear(i) || tried >= left) {
            if (tried >= left) {
                ++out.forced;
            }
            if (cross(at(prev[i]), at(i), at(next[i])) > 0) {
                out.triangles.insert(out.triangles.end(),
                                     {polygon[prev[i]], polygon[i], polygon[next[i]]});
            }
            next[prev[i]] = next[i];
            prev[next[i]] = prev[i];
            i = prev[i];
            --left;
            tried = 0;
            continue;
        }
        i = next[i];
        ++tried;
    }
    if (cross(at(prev[i]), at(i), at(next[i])) > 0) {
        out.triangles.insert(out.triangles.end(), {polygon[prev[i]], polygon[i], polygon[next[i]]});
    }
    return out;
}

std::array<std::uint32_t, 2> tile_holding(double latitude_deg, double longitude_deg, unsigned z) {
    const double n = std::ldexp(1.0, static_cast<int>(z));
    const double lat = std::clamp(latitude_deg, -85.0511287798, 85.0511287798) *
                       std::numbers::pi / 180.0;
    const double fx = (longitude_deg + 180.0) / 360.0 * n;
    const double fy = (1.0 - std::asinh(std::tan(lat)) / std::numbers::pi) / 2.0 * n;
    const auto cell = [n](double f) {
        return static_cast<std::uint32_t>(std::clamp(std::floor(f), 0.0, n - 1));
    };
    return {cell(fx), cell(fy)};
}

std::array<double, 2> tile_place(unsigned z, double x, double y) {
    const double n = std::ldexp(1.0, static_cast<int>(z));
    const double longitude = x / n * 360.0 - 180.0;
    const double latitude =
        std::atan(std::sinh(std::numbers::pi * (1.0 - 2.0 * y / n))) * 180.0 / std::numbers::pi;
    return {latitude, longitude};
}

TileFootprints footprints_in_tile(std::span<const std::uint8_t> tile, unsigned z,
                                  std::uint32_t x, std::uint32_t y) {
    TileFootprints out;
    for (const TileLayer& layer : read_vector_tile(tile, {"building", "building_part"})) {
        const bool outlines = layer.name == "building";
        const double extent = layer.extent;
        for (const TileFeature& feature : layer.features) {
            if (feature.type != TileGeometry::polygon) {
                ++out.not_polygons;
                continue;
            }
            if (truth_of(feature, "is_underground").value_or(false)) {
                ++out.underground;
                continue;
            }
            if (outlines && truth_of(feature, "has_parts").value_or(false)) {
                ++out.outlines_of_parts;
                continue;
            }
            double height = unknown_height_m;
            if (const auto h = number_of(feature, "height"); h && *h > 0) {
                height = *h;
            } else if (const auto f = number_of(feature, "num_floors"); f && *f > 0) {
                height = *f * metres_a_floor;
            }
            double bottom = 0.0;
            if (const auto h = number_of(feature, "min_height"); h && *h > 0) {
                bottom = *h;
            } else if (const auto f = number_of(feature, "min_floor"); f && *f > 0) {
                bottom = *f * metres_a_floor;
            }
            if (!(height <= tallest_believed_m)) {
                height = unknown_height_m;
            }
            if (!(bottom < height)) {
                bottom = 0.0;
            }
            for (const TilePolygon& polygon : feature.polygons) {
                Footprint footprint;
                footprint.height_m = height;
                footprint.min_height_m = bottom;
                for (const TileRing& ring : polygon.rings) {
                    Ring grid;
                    grid.reserve(ring.size());
                    for (const TilePoint& p : ring) {
                        grid.push_back({static_cast<double>(p[0]), static_cast<double>(p[1])});
                    }
                    const Ring cut = clip_to_square(grid, extent);
                    if (cut.size() < 3) {
                        if (footprint.rings.empty()) {
                            break; // its exterior is outside the tile: none of it is here
                        }
                        continue;
                    }
                    std::vector<std::array<double, 2>> places;
                    places.reserve(cut.size());
                    for (const Point& p : cut) {
                        places.push_back(tile_place(z, x + p[0] / extent, y + p[1] / extent));
                    }
                    footprint.rings.push_back(std::move(places));
                }
                if (!footprint.rings.empty()) {
                    out.footprints.push_back(std::move(footprint));
                }
            }
        }
    }
    return out;
}

std::string overture_buildings_url(std::string_view bucket, std::string_view release) {
    return std::string(bucket) + "/tiles/" + std::string(release) + "/buildings.pmtiles";
}

std::string overture_releases_url(std::string_view bucket) {
    return std::string(bucket) + "/?list-type=2&prefix=tiles/&delimiter=/";
}

namespace {

// Every release a listing names, oldest first.
std::vector<std::string> releases_listed(std::string_view listing) {
    std::vector<std::string> releases;
    constexpr std::string_view open = "<Prefix>tiles/";
    std::size_t at = 0;
    while ((at = listing.find(open, at)) != std::string_view::npos) {
        at += open.size();
        const std::size_t end = listing.find("/</Prefix>", at);
        if (end == std::string_view::npos) {
            break;
        }
        const std::string_view name = listing.substr(at, end - at);
        // YYYY-MM-DD.N: a date, a dot and a number.
        const bool dated =
            name.size() >= 12 && name[4] == '-' && name[7] == '-' && name[10] == '.' &&
            std::all_of(name.begin(), name.end(), [](char c) {
                return (c >= '0' && c <= '9') || c == '-' || c == '.';
            });
        if (dated) {
            releases.emplace_back(name);
        }
        at = end;
    }
    std::sort(releases.begin(), releases.end());
    return releases;
}

bool loopback(const std::string& source) {
    return dem_source_allowed(source);
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& path) {
    const FileSource file(path);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(file.size()));
    file.read(0, bytes);
    return bytes;
}

// A release that has gone from the bucket, or changed in it: what was kept
// of it in `directory` is to be read again.
struct ReleaseGone : std::runtime_error {
    ReleaseGone(const std::string& what, std::filesystem::path kept)
        : std::runtime_error(what), directory(std::move(kept)) {}
    std::filesystem::path directory;
};

} // namespace

std::optional<std::string> newest_overture_release(std::string_view listing) {
    const std::vector<std::string> releases = releases_listed(listing);
    if (releases.empty()) {
        return std::nullopt;
    }
    return releases.back();
}

std::string buildings_bucket() {
    const std::string instead = platform::buildings_source();
    if (instead.empty()) {
        return std::string(overture_bucket);
    }
    if (!loopback(instead)) {
        throw DemError("GLIDESLOPE_BUILDINGS_SOURCE is \"" + instead +
                       "\": it must be http:// or https:// to 127.0.0.1, [::1] or "
                       "localhost, with a port or without");
    }
    return instead;
}

// The archive of one release, as it is being read.
struct BuildingArchive::Opened {
    std::string release;
    std::string url;
    std::string etag;
    std::uint64_t size = 0;
    std::filesystem::path directory;
    std::unique_ptr<PmtilesArchive> archive; // its directories, under the lock
};

namespace {

// What a cache keeps of an archive it has read: its ETag and size.
constexpr std::string_view kept_archive_magic = "glideslope buildings archive";

// An ETag as a directory's name: its letters, digits and dashes alone.
std::string etag_directory(const std::string& etag) {
    std::string name = "etag-";
    for (const char c : etag) {
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-') {
            name += c;
        }
    }
    return name;
}

} // namespace

BuildingArchive::BuildingArchive(std::filesystem::path cache, RangeFetch fetch,
                                 std::string bucket, Clock now)
    : cache_(std::move(cache) / "buildings"), fetch_(std::move(fetch)),
      bucket_(std::move(bucket)), now_(std::move(now)) {}

std::string BuildingArchive::release() const {
    const std::lock_guard lock(mutex_);
    return opened_ ? opened_->release : std::string();
}

int BuildingArchive::ranges_fetched() const {
    return ranges_fetched_.load();
}

std::shared_ptr<BuildingArchive::Opened> BuildingArchive::open(bool again) {
    // Called under the lock.
    if (opened_ && !again) {
        return opened_;
    }
    std::filesystem::create_directories(cache_);
    const std::filesystem::path chosen = cache_ / "release.txt";
    const auto seconds_now = std::chrono::duration_cast<std::chrono::seconds>(
                                 now_().time_since_epoch())
                                 .count();
    // The releases to try, newest first.
    std::vector<std::string> releases;
    std::string kept_release;
    long long kept_asked = 0;
    if (std::ifstream in(chosen); in) {
        in >> kept_release >> kept_asked;
    }
    const bool kept_fresh = !again && !kept_release.empty() &&
                            seconds_now - kept_asked < 24 * 60 * 60 && seconds_now >= kept_asked;
    if (kept_fresh) {
        releases.push_back(kept_release);
    } else {
        const std::string url = overture_releases_url(bucket_);
        try {
            const platform::HttpResponse r = get_range(fetch_, url, {});
            if (r.status != 200) {
                throw DemError("could not list " + url + ": status " + std::to_string(r.status));
            }
            std::vector<std::string> listed =
                releases_listed(std::string_view(reinterpret_cast<const char*>(r.body.data()),
                                                 r.body.size()));
            releases.assign(listed.rbegin(), listed.rend());
            if (releases.empty()) {
                throw DemError(url + " lists no release of buildings");
            }
        } catch (const DemError&) {
            // Offline, or the bucket not answering: the release read before,
            // if there is one, is still in the cache.
            if (kept_release.empty() || again) {
                throw;
            }
            releases.push_back(kept_release);
        }
    }

    std::string why;
    for (const std::string& release : releases) {
        auto opened = std::make_shared<Opened>();
        opened->release = release;
        opened->url = overture_buildings_url(bucket_, release);
        const std::filesystem::path release_directory = cache_ / release;
        std::filesystem::create_directories(release_directory);
        const std::filesystem::path kept = release_directory / "archive.txt";
        if (std::ifstream in(kept); in) {
            std::string magic;
            std::getline(in, magic);
            if (magic == kept_archive_magic) {
                in >> opened->etag >> opened->size;
            }
        }
        if (opened->etag.empty()) {
            const platform::HttpResponse r =
                get_range(fetch_, opened->url, {{"Range", range_header(0, pmtiles_root_within - 1)}});
            if (r.status == 403 || r.status == 404) {
                why += " " + release + ": status " + std::to_string(r.status) + ";";
                continue;
            }
            const std::optional<ContentRange> range = content_range(r);
            const auto etag = r.headers.find("etag");
            if (r.status != 206 || !range || range->first != 0 || etag == r.headers.end()) {
                throw DemError("could not download " + opened->url + " " +
                               range_header(0, pmtiles_root_within - 1) + ": status " +
                               std::to_string(r.status));
            }
            opened->etag = etag->second;
            opened->etag.erase(std::remove(opened->etag.begin(), opened->etag.end(), '"'),
                               opened->etag.end());
            opened->size = range->size;
            ++ranges_fetched_;
            opened->directory = release_directory / etag_directory(opened->etag);
            std::filesystem::create_directories(opened->directory);
            put_in_place(opened->directory / ("0-" + std::to_string(r.body.size()) + ".bin"),
                         r.body);
            std::ostringstream text;
            text << kept_archive_magic << "\n" << opened->etag << " " << opened->size << "\n";
            const std::string s = text.str();
            put_in_place(kept, std::vector<std::uint8_t>(s.begin(), s.end()));
        }
        // **The ranges kept are named by the ETag they are of**, in a
        // directory of their own: a range fetched under the old ETag, put in
        // place while another thread found the archive changed, is never
        // read as the new one's.
        opened->directory = release_directory / etag_directory(opened->etag);
        std::filesystem::create_directories(opened->directory);
        std::weak_ptr<Opened> weak = opened;
        opened->archive = std::make_unique<PmtilesArchive>(
            [this, weak](std::uint64_t offset, std::uint64_t length) {
                const std::shared_ptr<Opened> o = weak.lock();
                if (!o) {
                    throw DemError("the buildings archive was let go while it was read");
                }
                return read_range(*o, offset, length);
            });
        {
            std::ofstream out(chosen, std::ios::trunc);
            out << release << " " << (kept_fresh ? kept_asked : seconds_now) << "\n";
        }
        opened_ = opened;
        return opened;
    }
    throw DemError("no release of buildings in " + bucket_ + " could be read:" + why);
}

std::vector<std::uint8_t> BuildingArchive::read_range(const Opened& o, std::uint64_t offset,
                                                      std::uint64_t length) {
    if (offset >= o.size) {
        return {};
    }
    length = std::min(length, o.size - offset);
    if (length == 0) {
        return {};
    }
    const std::filesystem::path path =
        o.directory / (std::to_string(offset) + "-" + std::to_string(length) + ".bin");
    if (file_is_there(path)) {
        std::vector<std::uint8_t> bytes = read_file(path);
        if (bytes.size() == length) {
            return bytes;
        }
        world::take_away(path);
    }
    const std::uint64_t last = offset + length - 1;
    const platform::HttpResponse r = get_range(
        fetch_, o.url, {{"Range", range_header(offset, last)}, {"If-Match", "\"" + o.etag + "\""}});
    if (r.status == 403 || r.status == 404) {
        throw ReleaseGone(o.url + ": status " + std::to_string(r.status), o.directory);
    }
    if (r.status == 412) {
        throw ReleaseGone(o.url + " is no longer the file whose ETag was " + o.etag,
                          o.directory);
    }
    const std::optional<ContentRange> range = content_range(r);
    if (r.status != 206 || !range || range->first != offset || range->last != last ||
        range->size != o.size || r.body.size() != length) {
        throw DemError("could not download " + o.url + " " + range_header(offset, last) +
                       ": status " + std::to_string(r.status));
    }
    ++ranges_fetched_;
    put_in_place(path, r.body);
    return r.body;
}

std::optional<TileFootprints> BuildingArchive::tile(std::uint32_t x, std::uint32_t y) {
    for (int attempt = 0;; ++attempt) {
        try {
            std::shared_ptr<Opened> o;
            std::optional<PmtilesArchive::Place> place;
            PmtilesCompression compression = PmtilesCompression::none;
            {
                const std::lock_guard lock(mutex_);
                o = open(false);
                place = o->archive->locate(buildings_zoom, x, y);
                compression = o->archive->header().tile_compression;
            }
            if (!place) {
                return std::nullopt;
            }
            // The tile itself is read outside the lock, so that several are
            // had at once.
            const std::vector<std::uint8_t> bytes = read_range(*o, place->offset, place->length);
            if (bytes.size() != place->length) {
                throw PmtilesError("a buildings tile runs past the end of its archive");
            }
            return footprints_in_tile(pmtiles_decompress(bytes, compression), buildings_zoom, x,
                                      y);
        } catch (const ReleaseGone& e) {
            if (attempt > 0) {
                throw DemError(std::string("the buildings' release went away twice: ") + e.what());
            }
            // What said which file its ranges were of is taken away, so the
            // release is opened anew; the ranges themselves are in their
            // ETag's directory, which nothing of another ETag reads.
            std::error_code ignored;
            std::filesystem::remove(e.directory.parent_path() / "archive.txt", ignored);
            std::filesystem::remove_all(e.directory, ignored);
            const std::lock_guard lock(mutex_);
            open(true);
        }
    }
}

} // namespace glideslope::world
