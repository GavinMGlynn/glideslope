#include "world/horizon.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace glideslope::world {

namespace {

constexpr double pi = std::numbers::pi;
constexpr double to_rad = pi / 180.0;

double wrap(double x) { // into (-pi, pi]
    x = std::fmod(x + pi, 2.0 * pi);
    return (x <= 0.0 ? x + 2.0 * pi : x) - pi;
}

} // namespace

double nearest_angle_rad(double beta, double lambda, double south, double north,
                         double west, double east) {
    double width = east - west;
    if (width < 0.0) {
        width += 2.0 * pi;
    }
    double from_west = std::fmod(lambda - west, 2.0 * pi);
    if (from_west < 0.0) {
        from_west += 2.0 * pi;
    }
    const bool across = from_west <= width;
    if (across && beta >= south && beta <= north) {
        return 0.0;
    }
    const auto angle = [beta, lambda](double b2, double l2) {
        const double c = std::sin(beta) * std::sin(b2) +
                         std::cos(beta) * std::cos(b2) * std::cos(l2 - lambda);
        return std::acos(std::clamp(c, -1.0, 1.0));
    };
    // Along a parallel, nearest where the longitude is: inside, or at the
    // nearer edge.
    const double nearest_lambda =
        across ? lambda
               : (std::abs(wrap(lambda - west)) <= std::abs(wrap(lambda - east)) ? west
                                                                                  : east);
    double best = std::min(angle(south, nearest_lambda), angle(north, nearest_lambda));
    // Along each meridian edge, nearest at tan(b) = tan(beta) / cos(dl), kept
    // to the edge; past a quarter turn away, at one of its ends.
    for (const double edge : {west, east}) {
        const double c = std::cos(wrap(edge - lambda));
        best = std::min({best, angle(south, edge), angle(north, edge)});
        if (c > 0.0) {
            const double b2 = std::clamp(std::atan(std::tan(beta) / c), south, north);
            best = std::min(best, angle(b2, edge));
        }
    }
    return best;
}

bool seen_past_horizon(const Ecef& eye, const GeoRectangle& rectangle, double highest_m) {
    const double a = Wgs84::a - horizon_below_m;
    const double b = Wgs84::b - horizon_below_m;
    const double sx = eye.x / a;
    const double sy = eye.y / a;
    const double sz = eye.z / b;
    const double e = std::sqrt(sx * sx + sy * sy + sz * sz);
    if (e <= 1.0) {
        return true; // under the shrunk Earth: say nothing
    }
    // The largest scaled radius a point `highest_m` up can have.
    const double q = (Wgs84::a + std::max(highest_m, 0.0)) / b;
    const double reach = std::acos(1.0 / e) + std::acos(1.0 / q) + horizon_slack_rad;
    const double eye_beta = std::atan2(sz, std::hypot(sx, sy));
    const double eye_lambda = std::atan2(sy, sx);
    const double ratio = b / a;
    const auto reduced = [ratio](double latitude_deg) {
        return std::atan(ratio * std::tan(latitude_deg * to_rad));
    };
    return nearest_angle_rad(eye_beta, eye_lambda, reduced(rectangle.south_deg),
                             reduced(rectangle.north_deg), rectangle.west_deg * to_rad,
                             rectangle.east_deg * to_rad) <= reach;
}

} // namespace glideslope::world
