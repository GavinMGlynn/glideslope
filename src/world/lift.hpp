#pragma once

// Air that rises and sinks: thermals, and the ground's own lift - ridge lift
// and mountain waves.
//
// Like gusts and turbulence (world/air_motion.hpp), each is a function of
// place, time and the weather alone, so every machine flies the same air.
//
// **Thermals** are Allen's updraft model (NASA/TM-2006-213477, 2006),
// transcribed from his MATLAB (its appendix B): in a convective layer zi deep,
// with a convective velocity w*, an updraft's mean speed at height z is
// w* (z/zi)^(1/3) (1 - 1.1 z/zi) over an outer radius of
// max(10 m, 0.102 (z/zi)^(1/3) (1 - 0.25 z/zi) zi); its speed across that is
// his bell, fitted to Konovalov's measured updrafts; a ring of sinking air
// rings it in the layer's upper half; and between updrafts the air sinks as
// much as they raise. Where his model places updrafts at random, here one
// stands in each cell of a square grid, its place and strength drawn from the
// seed - his count in an area, 0.6 X Y / (zi r2), taken at z/zi = 0.4 where
// Lenschow measured their spacing, sets the grid's size. Each lives twenty
// minutes, growing over its first three and fading over its last three, and
// the next rises elsewhere in its cell; where two overlap, what each adds to
// the sink between them is added. His mean updraught at the layer's top is
// not nought but -0.1 w*, and above it there are none, so they fade to
// nothing over the layer's top tenth: the air steps nothing there.
//
// **Only from land.** Where the ground beneath is known (ThermalFeet), a
// thermal rises only where its foot, when it began, was not open water, and
// it is carried on for the rest of its life wherever the wind takes it, as
// one rising off a coast is carried out to sea. The sink between thermals is
// as much less as fewer thermals rise about it: each cell's share of the
// sink is whether its thermal rose from land, eased from one thermal's to
// the next's as each fades and the next grows, and a place takes the cells'
// shares about it bilinearly, so that crossing a coast steps nothing. Over
// open water, farther from land than a thermal is carried in its life, the
// air neither rises nor sinks.
//
// **Ridge lift and mountain waves** are linear theory: air of buoyancy
// frequency N crossing terrain h(x) at a speed U is displaced upwards by
//   eta(k, z) = h(k) e^(i m z),   m = sign(k) sqrt(l^2 - k^2),   l = N / U,
// for each wavenumber k along the wind - a wave carrying its energy upwards
// where |k| < l, and dying away with height, e^(-sqrt(k^2 - l^2) z), where it
// is shorter - and the vertical wind is U d(eta)/dx. At the ground it is the
// terrain's own slope - lift on the windward side, sink in the lee - and
// above, waves leaning into the wind. Over a ridge so wide that its waves are
// all much longer than 2 pi / l this is Queney's hydrostatic solution (1948),
// and with no stability, potential flow. The terrain is taken
// along the wind through the aircraft, 256 samples 250 m apart, less their
// median and tapered to it over the outermost 8 km at each end; nothing across
// the wind is seen. Heights are measured from that median, except near the
// ground, where the ground beneath takes its place, fading over 500 m.

#include "world/air_motion.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <stdexcept>
#include <utility>
#include <vector>

namespace glideslope::world {

// A convective layer: its depth above the ground, zi, and its convective
// velocity, w*. No thermals rise in a layer with no velocity.
struct Convection {
    double depth_m = 0.0;
    double velocity_mps = 0.0;
};

// The convective layer over ground `ground_m` above sea level whose air is at
// `surface_temperature_c`, under an environment whose temperature at a height
// above sea level is `environment_c`: a parcel 1 C warmer than the surface
// air, cooling at the dry adiabatic 9.8 C a kilometre, rises to where the
// environment is as warm, up to 4 km. A layer under 300 m has no velocity;
// otherwise it grows with the layer's depth as Deardorff's scale does under a
// steady heating, 2 m/s for 1,500 m - within the spread of Allen's
// measurements (his table 2). In a surface wind over 25 kt there are none, as
// in Allen's.
Convection convection(double surface_temperature_c, double ground_m,
                      double surface_wind_mps,
                      const std::function<double(double height_msl_m)>& environment_c);

// Allen's mean updraft (his equation 11) and outer radius (12) at a height
// above the ground.
double allen_mean_updraught(const Convection& convection, double height_m);
double allen_radius(const Convection& convection, double height_m);

// The side of the grid's cells, one thermal to each.
double thermal_spacing_m(const Convection& convection);

// The sink between thermals at a height: Allen's (his equation 21), for one
// thermal to each cell, as many alive on average as their lives allow.
double environment_sink(const Convection& convection, double height_m);

// One updraft's vertical wind `distance_m` from its centre, `height_m` above
// the ground, `gain` times Allen's mean strength, in air sinking at `sink_mps`
// between updrafts: his run_model2_3 for that updraft alone.
double allen_updraught(const Convection& convection, double height_m, double distance_m,
                       double gain, double sink_mps);

// The thermal in the cell holding a point - metres east and north of the
// pattern's origin - at `time_s`: where it stands, its strength as a multiple
// of Allen's, and how alive it is, 0 not at all to 1 in its prime.
struct Thermal {
    double east = 0.0;
    double north = 0.0;
    double gain = 0.0;
    double life = 0.0;
    // When it began to rise, on the same clock.
    double born_s = 0.0;
};
Thermal thermal_in_cell(std::uint64_t seed, const Convection& convection, double east,
                        double north, double time_s);

// The thermals' vertical wind at `position` - metres east and north of the
// pattern's origin, the wind's carrying already taken off, and up from the
// ground - at `time_s`: the sink between them, and what each thermal near adds
// to it as alive as it is.
double thermal_updraught(std::uint64_t seed, const Convection& convection,
                         const Enu& position, double time_s);

// **The ground thermals rise from**: whether a place - metres east and north
// of where the pattern's origin is at time 0 - is land a thermal may rise
// from, and how the pattern drifts, so that a thermal standing at a pattern
// position p began at p + drift times when it was born.
struct ThermalFeet {
    std::function<bool(double east_m, double north_m)> land;
    double drift_east_mps = 0.0;
    double drift_north_mps = 0.0;
};

// The same, rising only from `feet`'s land (above).
double thermal_updraught(std::uint64_t seed, const Convection& convection,
                         const Enu& position, double time_s, const ThermalFeet& feet);

// The terrain along the wind: the ground's height above sea level `along_m`
// metres downwind of the aircraft (upwind negative).
using TerrainAlong = std::function<double(double along_m)>;

inline constexpr int terrain_samples = 256;
inline constexpr double terrain_sample_spacing_m = 250.0;

// The vertical wind the terrain makes `height_msl_m` above sea level, in a
// wind of `speed_mps` across it - none under 1 m/s - and air of buoyancy
// frequency `buoyancy_frequency`, in radians a second; 0 for none, when every
// disturbance dies away with height.
double terrain_updraught(const TerrainAlong& terrain, double height_msl_m,
                         double speed_mps, double buoyancy_frequency);

// **Lee waves trapped under a stable layer: Scorer's two layers** (Scorer
// 1949, Q. J. R. Meteorol. Soc. 75, 41). The air's Scorer parameter, l = N/U,
// is `lower_per_m` below `top_msl_m` and `upper_per_m` above it. In each
// layer the displacement of a wavenumber k goes as e^(+-i m z), m^2 = l^2 -
// k^2, and the two are matched at the top, the displacement and its slope
// the same each side; above, it carries its energy up or dies away, as in
// one layer. Where the lower layer's l is enough the greater - (l1^2 -
// l2^2) H^2 > pi^2 / 4, H the layer's depth - some wavenumbers between l2
// and l1 are trapped: they die away above the top and are reflected from
// it, a resonance where tan(m1 H) = -m1 / q, q^2 = k^2 - l2^2. Each such
// wave goes on downwind of the terrain that makes it, undiminished, and is
// not upwind of it: a lee wave train, at the wavelength 2 pi / k of the
// resonance. Its share is worked out exactly, by the residue of the
// resonance, from the terrain upwind; the rest is the transform's sum as in
// one layer (lift.cpp). A layer of the same l above and below, or the top
// at or below the ground, is one layer, the same to the last bit as
// terrain_updraught with N = l U.
struct Scorer {
    double lower_per_m = 0.0;
    double upper_per_m = 0.0;
    double top_msl_m = 0.0;
};

// One layer: l = N / U above and below, none in a wind under 1 m/s.
Scorer one_layer(double buoyancy_frequency, double speed_mps);

// terrain_updraught in Scorer's two layers.
double terrain_updraught(const TerrainAlong& terrain, double height_msl_m,
                         double speed_mps, const Scorer& scorer);

// **The wavenumbers two layers trap**, radians a metre, shortest wave first,
// for a lower layer `depth_m` deep: each root of tan(m1 H) = -m1 / q between
// l2 and l1. None for one layer, or a lower layer too weak or too shallow.
std::vector<double> trapped_wavenumbers(const Scorer& scorer, double depth_m);

// The terrain's transform: its samples, and as many again of level ground
// beyond them (lift.cpp says why).
inline constexpr int terrain_transform_size = 2 * terrain_samples;

// **The terrain along the wind through a place, transformed**: the median of
// its samples, and the transform of the samples less it, tapered, for each
// wavenumber below the highest - what terrain_updraught makes of them before
// it looks at the height. Index 0, the mean, is nought.
struct TerrainSpectrum {
    double reference_m = 0.0;
    std::array<double, terrain_transform_size / 2> re{};
    std::array<double, terrain_transform_size / 2> im{};
    // The samples less the median, tapered, from beneath (0) to the farthest
    // upwind: what a trapped wave is made of.
    std::array<double, terrain_samples / 2 + 1> upwind{};
};
TerrainSpectrum terrain_spectrum(const TerrainAlong& terrain);

// terrain_updraught from the terrain's transform and the ground beneath:
// the same to the last bit, given terrain_spectrum(terrain) and terrain(0).
double terrain_updraught(const TerrainSpectrum& spectrum, double beneath_m,
                         double height_msl_m, double speed_mps, double buoyancy_frequency);
double terrain_updraught(const TerrainSpectrum& spectrum, double beneath_m,
                         double height_msl_m, double speed_mps, const Scorer& scorer);

// **How far apart the places are whose terrain is transformed**, degrees of
// latitude and of longitude: 1/480, 232 m north and south, and less east
// and west by the cosine of the latitude. The lift's shortest waves are
// twice the samples' spacing, 500 m.
inline constexpr double ground_lift_lattice_deg = 1.0 / 480.0;

// **Ground not had yet**: what a ground that never waits throws for a place
// whose ground it has asked for and has not got - a DEM tile being fetched.
struct GroundNotHad : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// **How long ground that arrives in flight takes to come in**, seconds of the
// session's clock: a place's share of the lift grows from nought to all of it
// over this, from when its ground was last found not had. In one step it was
// a bump, 0.17 m/s over the hills north of Sydney (docs/status, 2026-12-08).
inline constexpr double ground_arrives_over_s = 5.0;

// **The ground's lift, cheaply enough to be flown again**: terrain_updraught
// over a lattice of places fixed on the Earth, each place's terrain along the
// wind transformed once and kept, and the transforms of the four about a
// place blended by how near it is to each - linearly, as is the vertical wind
// they make - over the ground beneath, blended from theirs the same way. A
// place's transform is made the first time it is wanted, 256 heights of the
// ground and a transform; after that the lift is one sum over the
// wavenumbers. **Pure in place**, but for ground arriving (below): what was
// made before, and in what order, changes nothing - a client flying a step
// again meets what the server met there. Made for one thread.
//
// **A place whose ground is not had** - the ground throws a
// std::runtime_error: GroundNotHad, a DEM tile not yet fetched, or a fetch
// that failed - lifts nothing, and **is not kept**: it is made when it is
// next wanted. So the step never waits on the network where the ground does
// not (GroundNotHad), and two machines differ only while one has a tile the
// other has not yet, and for ground_arrives_over_s after.
//
// **Its ground had, it comes in over ground_arrives_over_s**, not in a step:
// its share is how long it is, on the session's clock, since it was last
// found not had. The four about a place are blended by their shares as well
// as their nearness, so the lift steps neither as a tile arrives nor as an
// aircraft flies to or from where one is missing. A step flown again from
// before the tile arrived meets what it met: nothing. Ground never found
// missing is all there from the first, to the last bit. **The clock moving is
// the fade moving**: a client joining across half a second's round trip has
// its estimate of the session's clock moved by as much at the server's first
// word, and a tile arriving just then comes in a tenth at once.
class GroundLift {
public:
    using Ground = std::function<double(double latitude_deg, double longitude_deg)>;
    explicit GroundLift(Ground ground) : ground_(std::move(ground)) {}

    // The vertical wind the terrain makes at a place, `height_msl_m` above
    // the sea, in a wind blowing towards north and east at those speeds, in
    // air of `buoyancy_frequency`, at `time_s` on the session's clock; none in
    // a wind under 1 m/s.
    double updraught(double latitude_deg, double longitude_deg, double height_msl_m,
                     double wind_north_mps, double wind_east_mps, double buoyancy_frequency,
                     double time_s);
    // The same in Scorer's two layers.
    double updraught(double latitude_deg, double longitude_deg, double height_msl_m,
                     double wind_north_mps, double wind_east_mps, const Scorer& scorer,
                     double time_s);

    // The ground beneath a place at `time_s`, blended from the four places
    // about it - the ground at the place itself would step where it alone is
    // had, or is not - or `otherwise_m` where it is not
    // had, coming in from one to the other as the lift does.
    double beneath(double latitude_deg, double longitude_deg, double otherwise_m,
                   double time_s);

    // How many places' transforms have been made, all told: what the lift
    // has cost beyond its sums.
    std::size_t transforms_made() const { return made_; }
    // How many times a place's ground was not had, all told.
    std::size_t not_had() const { return not_had_; }

    // **The most transforms kept**, 2,048 of 5 kB: past that all are let go
    // and made again as they are wanted.
    static constexpr std::size_t most_kept = 2048;

private:
    struct Place {
        TerrainSpectrum spectrum;
        double ground_m = 0.0;
    };
    // When each place's ground was last found not had, by row and column.
    using Missing = std::map<std::pair<long, long>, double>;
    void missing_at(Missing& missing, long row, long column, double time_s);
    // How much of a place has come in at `time_s`, 0 to 1.
    static double share(const Missing& missing, long row, long column, double time_s);
    // The place's transform, or null when its ground is not had.
    const Place* place(std::size_t direction, long row, long column, double time_s);

    Ground ground_;
    // Each wind's direction, north and east, and its places by row and column.
    struct Direction {
        double north = 0.0;
        double east = 0.0;
        std::map<std::pair<long, long>, Place> places;
        Missing missing;
    };
    std::vector<Direction> directions_;
    // The same for the ground at each place alone (beneath).
    Missing beneath_missing_;
    std::size_t kept_ = 0;
    std::size_t made_ = 0;
    std::size_t not_had_ = 0;
};

} // namespace glideslope::world
