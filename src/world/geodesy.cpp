#include "world/geodesy.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace glideslope::world {

namespace {

constexpr double to_rad = std::numbers::pi / 180.0;
constexpr double to_deg = 180.0 / std::numbers::pi;

} // namespace

Ecef to_ecef(const Geodetic& g) {
    const double lat = g.latitude_deg * to_rad;
    const double lon = g.longitude_deg * to_rad;
    const double sin_lat = std::sin(lat);
    const double cos_lat = std::cos(lat);
    // Prime vertical radius of curvature.
    const double n = Wgs84::a / std::sqrt(1.0 - Wgs84::e2 * sin_lat * sin_lat);
    return {(n + g.height_m) * cos_lat * std::cos(lon),
            (n + g.height_m) * cos_lat * std::sin(lon),
            (n * (1.0 - Wgs84::e2) + g.height_m) * sin_lat};
}

Geodetic to_geodetic(const Ecef& e) {
    // H. Vermeille, "Computing geodetic coordinates from geocentric
    // coordinates", Journal of Geodesy 78 (2004), with the stable form of its
    // final step for points near the equatorial plane.
    const double a2 = Wgs84::a * Wgs84::a;
    const double e4 = Wgs84::e2 * Wgs84::e2;
    const double p = (e.x * e.x + e.y * e.y) / a2;
    const double q = (1.0 - Wgs84::e2) / a2 * e.z * e.z;
    const double r = (p + q - e4) / 6.0;
    const double s = e4 * p * q / (4.0 * r * r * r);
    const double t = std::cbrt(1.0 + s + std::sqrt(s * (2.0 + s)));
    const double u = r * (1.0 + t + 1.0 / t);
    const double v = std::sqrt(u * u + e4 * q);
    const double w = Wgs84::e2 * (u + v - q) / (2.0 * v);
    const double k = std::sqrt(u + v + w * w) - w;
    const double d = k * std::hypot(e.x, e.y) / (k + Wgs84::e2);
    const double horizontal = std::hypot(d, e.z);

    Geodetic g;
    g.latitude_deg = 2.0 * std::atan2(e.z, d + horizontal) * to_deg;
    g.longitude_deg = (e.x == 0.0 && e.y == 0.0) ? 0.0 : std::atan2(e.y, e.x) * to_deg;
    g.height_m = (k + Wgs84::e2 - 1.0) / k * horizontal;
    return g;
}

double distance(const Ecef& p, const Ecef& q) {
    return std::sqrt((p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y) +
                     (p.z - q.z) * (p.z - q.z));
}


namespace {

constexpr double mean_radius_m = 6371000.0;

struct Unit {
    double x, y, z;
};

Unit unit_of(const Geodetic& g) {
    const double lat = g.latitude_deg * to_rad;
    const double lon = g.longitude_deg * to_rad;
    return {std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat)};
}

double angle_between(const Unit& a, const Unit& b) {
    // atan2 of the cross product's length and the dot product: exact near 0.
    const double cx = a.y * b.z - a.z * b.y;
    const double cy = a.z * b.x - a.x * b.z;
    const double cz = a.x * b.y - a.y * b.x;
    return std::atan2(std::sqrt(cx * cx + cy * cy + cz * cz),
                      a.x * b.x + a.y * b.y + a.z * b.z);
}

} // namespace

double GreatCircle::length_m() const {
    return mean_radius_m * angle_between(unit_of(from), unit_of(to));
}

Geodetic GreatCircle::at(double flown_m) const {
    const double length = length_m();
    if (length <= 0.0) {
        return from;
    }
    const double f = flown_m / length;
    const Unit a = unit_of(from);
    const Unit b = unit_of(to);
    const double omega = length / mean_radius_m;
    const double wa = std::sin((1.0 - f) * omega) / std::sin(omega);
    const double wb = std::sin(f * omega) / std::sin(omega);
    const Unit p{wa * a.x + wb * b.x, wa * a.y + wb * b.y, wa * a.z + wb * b.z};
    return {std::atan2(p.z, std::hypot(p.x, p.y)) * to_deg, std::atan2(p.y, p.x) * to_deg,
            from.height_m + (to.height_m - from.height_m) * std::clamp(f, 0.0, 1.0)};
}

Ecef ned_to_ecef(const Geodetic& at, double north, double east, double down) {
    const double lat = at.latitude_deg * to_rad;
    const double lon = at.longitude_deg * to_rad;
    const double sin_lat = std::sin(lat);
    const double cos_lat = std::cos(lat);
    const double sin_lon = std::sin(lon);
    const double cos_lon = std::cos(lon);
    // The local basis in ECEF. Up is the ellipsoid normal; down is its
    // negative, which is why the signs below are the way they are.
    Ecef out;
    out.x = -sin_lat * cos_lon * north - sin_lon * east - cos_lat * cos_lon * down;
    out.y = -sin_lat * sin_lon * north + cos_lon * east - cos_lat * sin_lon * down;
    out.z = cos_lat * north - sin_lat * down;
    return out;
}

} // namespace glideslope::world
