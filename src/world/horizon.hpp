#pragma once

// **What the Earth's curve hides**: whether any of a rectangle of the ground
// can be seen from an eye, past the horizon. What the open terrain asks of
// every tile before loading it (gfx/terrain_tiles.cpp, HorizonExcluder).
//
// **Never hidden when it can be seen**: the Earth that hides is the WGS84
// ellipsoid shrunk by `horizon_below_m`, under any ground there is - the Dead
// Sea's shore is 430 m below sea level, and no sea is more than about 106 m
// below the ellipsoid - and the rectangle is taken at its highest everywhere.
//
// **Exact, as an ellipsoid's occlusion is**: scaled by its semi-axes, the
// shrunk ellipsoid is the unit sphere and straight lines stay straight, so a
// point of scaled radius q is seen from an eye of scaled radius e exactly when
// the angle between them is within acos(1/e) + acos(1/q). The rectangle's
// nearest direction is found on the unit sphere, its latitudes made reduced
// ones, where a point on the surface lies scaled; a point raised along its
// normal lies off that by less than `horizon_slack_rad`, and its scaled radius
// is taken at the largest any point of that height can have.

#include "world/geodesy.hpp"
#include "world/terrain_mesh.hpp"

namespace glideslope::world {

inline constexpr double horizon_below_m = 1000.0;
inline constexpr double horizon_slack_rad = 2e-3;

// Whether any point of `rectangle` - west less than east, or west past east
// across 180 degrees - `highest_m` or less above the ellipsoid, can be seen
// from `eye` past the shrunk Earth. An eye under it says yes.
bool seen_past_horizon(const Ecef& eye, const GeoRectangle& rectangle, double highest_m);

// The least angle on the unit sphere, in radians, between the direction at
// latitude `beta` and longitude `lambda` and any in [south, north] by
// [west, east], all in radians; west to east may cross 180 degrees.
double nearest_angle_rad(double beta, double lambda, double south, double north,
                         double west, double east);

} // namespace glideslope::world
