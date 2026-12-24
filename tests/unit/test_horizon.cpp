#include "harness.hpp"

#include "world/geodesy.hpp"
#include "world/horizon.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

using glideslope::test::check;
using glideslope::world::Ecef;
using glideslope::world::GeoRectangle;
using glideslope::world::Geodetic;
using glideslope::world::Wgs84;

namespace {

constexpr double to_rad = std::numbers::pi / 180.0;

// Whether the straight line from `eye` to `p` stays clear of the shrunk
// ellipsoid: no root of the scaled segment's meeting the unit sphere between
// its ends.
bool clear(const Ecef& eye, const Ecef& p) {
    const double a = Wgs84::a - glideslope::world::horizon_below_m;
    const double b = Wgs84::b - glideslope::world::horizon_below_m;
    const double ox = eye.x / a, oy = eye.y / a, oz = eye.z / b;
    const double dx = (p.x - eye.x) / a, dy = (p.y - eye.y) / a, dz = (p.z - eye.z) / b;
    const double qa = dx * dx + dy * dy + dz * dz;
    const double qb = 2.0 * (ox * dx + oy * dy + oz * dz);
    const double qc = ox * ox + oy * oy + oz * oz - 1.0;
    const double disc = qb * qb - 4.0 * qa * qc;
    if (disc < 0.0) {
        return true;
    }
    const double t1 = (-qb - std::sqrt(disc)) / (2.0 * qa);
    const double t2 = (-qb + std::sqrt(disc)) / (2.0 * qa);
    return t2 <= 0.0 || t1 >= 1.0;
}

double wrap_deg(double x) {
    while (x > 180.0) x -= 360.0;
    while (x <= -180.0) x += 360.0;
    return x;
}

} // namespace

// **A tile the eye can see is never taken for one behind the horizon.** Eyes
// from 2 m to 65,000 ft, at the equator, mid-latitudes and the poles, either
// side of 180 degrees; tiles of a cell and of a ten-degree square around them
// at every offset out past the horizon, up to 0, 3,000 and 9,000 m, one across
// 180 degrees. Each tile is sampled 21 by 21 at its highest, and if a straight
// line from the eye reaches any sample past the shrunk Earth, the horizon must
// say the tile is seen. And it must not say every tile is: of those no sample
// can be seen, most are excluded - the horizon culls.
GLIDESLOPE_TEST(a_tile_the_eye_can_see_is_never_hidden_by_the_horizon_and_most_it_cannot_are) {
    const std::vector<double> latitudes{-90.0, -60.0, -33.9, 0.0, 30.0, 60.0, 89.9};
    const std::vector<double> longitudes{-179.6, 0.25, 151.2, 179.7};
    const std::vector<double> heights{2.0, 1500.0, 10000.0, 19812.0};
    const std::vector<double> offsets{-25.0, -12.0, -6.0, -3.0, -1.5, 0.0, 1.5, 3.0, 6.0, 12.0, 25.0};
    const std::vector<double> sizes{1.0, 10.0};
    const std::vector<double> highest{0.0, 3000.0, 9000.0};
    long walked = 0;
    long seen_by_line = 0;
    long hidden_by_line = 0;
    long hidden_and_excluded = 0;
    for (const double lat : latitudes) {
        for (const double lon : longitudes) {
            for (const double h : heights) {
                const Ecef eye = glideslope::world::to_ecef({lat, lon, h});
                for (const double dlat : offsets) {
                    for (const double dlon : offsets) {
                        for (const double size : sizes) {
                            for (const double top : highest) {
                                ++walked;
                                const double south =
                                    std::clamp(lat + dlat - size / 2.0, -90.0, 90.0 - size);
                                const double west = wrap_deg(lon + dlon - size / 2.0);
                                const double east = wrap_deg(west + size);
                                const GeoRectangle r{south, west, south + size, east};
                                bool visible = false;
                                for (int i = 0; i <= 20 && !visible; ++i) {
                                    for (int j = 0; j <= 20 && !visible; ++j) {
                                        const Geodetic p{south + size * i / 20.0,
                                                         wrap_deg(west + size * j / 20.0), top};
                                        visible = clear(eye, glideslope::world::to_ecef(p));
                                    }
                                }
                                const bool said = glideslope::world::seen_past_horizon(eye, r, top);
                                if (visible) {
                                    ++seen_by_line;
                                    check(said, "a tile seen from " + std::to_string(lat) + "," +
                                                    std::to_string(lon) + " at " +
                                                    std::to_string(h) + " m is hidden: " +
                                                    std::to_string(south) + "," +
                                                    std::to_string(west) + " size " +
                                                    std::to_string(size) + " up to " +
                                                    std::to_string(top) + " m");
                                } else {
                                    ++hidden_by_line;
                                    hidden_and_excluded += said ? 0 : 1;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    const long asked = 7L * 4 * 4 * 11 * 11 * 2 * 3;
    check(walked == asked, std::to_string(walked) + " tiles walked, not " + std::to_string(asked));
    check(seen_by_line > 0 && hidden_by_line > 0,
          "both seen and hidden tiles were walked: " + std::to_string(seen_by_line) + " and " +
              std::to_string(hidden_by_line));
    check(hidden_and_excluded * 4 >= hidden_by_line * 3,
          "of " + std::to_string(hidden_by_line) + " tiles no line reaches, " +
              std::to_string(hidden_and_excluded) + " excluded: under three in four");
}

// **The nearest direction over a rectangle** is the least of a dense walk of
// its points, never more and never much less: every eye direction on a grid
// over the sphere, against rectangles of every size, one across 180 degrees.
GLIDESLOPE_TEST(the_nearest_angle_to_a_rectangle_is_the_least_of_its_points) {
    struct Rect { double s, n, w, e; };
    const std::vector<Rect> rects{{-1, 0, 10, 11}, {30, 40, -20, -10}, {-90, -80, 0, 10},
                                  {80, 90, 170, 180}, {-5, 5, 179, -179}, {-60, 60, -90, 90}};
    long walked = 0;
    for (const Rect& rc : rects) {
        for (int bi = -18; bi <= 18; ++bi) {
            for (int li = -36; li < 36; ++li) {
                ++walked;
                const double beta = bi * 5.0 * to_rad;
                const double lambda = li * 5.0 * to_rad;
                const double nearest = glideslope::world::nearest_angle_rad(
                    beta, lambda, rc.s * to_rad, rc.n * to_rad, rc.w * to_rad, rc.e * to_rad);
                double width = rc.e - rc.w;
                if (width < 0) width += 360.0;
                double least = 10.0;
                for (int i = 0; i <= 200; ++i) {
                    for (int j = 0; j <= 200; ++j) {
                        const double b2 = (rc.s + (rc.n - rc.s) * i / 200.0) * to_rad;
                        const double l2 = (rc.w + width * j / 200.0) * to_rad;
                        const double c = std::sin(beta) * std::sin(b2) +
                                         std::cos(beta) * std::cos(b2) * std::cos(l2 - lambda);
                        least = std::min(least, std::acos(std::clamp(c, -1.0, 1.0)));
                    }
                }
                // The walk's points are at most half a step from any point.
                const double step = std::max(rc.n - rc.s, width) / 200.0 * to_rad;
                check(nearest <= least + 1e-9 && nearest >= least - step,
                      "the nearest angle " + std::to_string(nearest) + " against the walk's " +
                          std::to_string(least) + " at " + std::to_string(bi * 5) + "," +
                          std::to_string(li * 5));
            }
        }
    }
    check(walked == 6L * 37 * 72, std::to_string(walked) + " directions and rectangles walked");
}
