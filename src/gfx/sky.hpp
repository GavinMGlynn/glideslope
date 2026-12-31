#pragma once

// Weather you can see, drawn: a report's cloud, the haze its visibility makes,
// and rain or snow about the eye (world/sky.hpp says what each is).
//
// Each cloud deck is two sheets over a disc 60 km in radius about the station,
// following the Earth's curve: its base, grey, and its top, white, each with
// the deck's pattern as its texture's alpha, fading out over the disc's last
// 10 km. The pattern drifts with the deck's wind (world::deck_drift) across
// the disc, which stays where it is: the texture covers the disc and 15 km
// more all round, moved under the sheets as the cloud drifts, and is made
// again from the pattern where the drift has carried it each time the drift
// since it was made passes 12 km. Between the sheets each cloud has sides,
// opaque, from its base's edge to its top: upright, and above 40% of the
// deck's depth drawn in on the dome world::rounding_inset_m gives, the top
// sheet's texture the cloud shrunk by as much. Inside a deck where it is
// cloudy the haze is the cloud: 30 m of visibility, its grey. Rain falls as
// streaks and snow as flakes through a box 40 m across about the eye, and
// boxes each four times as large about it as far as they can be seen
// (falling_reach_m), below the lowest cloud - fixed in the world, so the eye
// moves through them - at 7 m/s for rain, 3 for drizzle and 1 for snow.

#include "gfx/renderer.hpp"
#include "world/metar.hpp"
#include "world/sky.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace glideslope::gfx {

// Where a report's station is: its latitude and longitude, its elevation
// above sea level, and the geoid's height there above the ellipsoid.
struct Station {
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    double elevation_m = 0.0;
    double geoid_m = 0.0;
};

// The cloud's colours, below and above, and inside it.
inline constexpr Colour cloud_base{0.62f, 0.64f, 0.68f, 1.0f};
inline constexpr Colour cloud_top{0.95f, 0.95f, 0.97f, 1.0f};
inline constexpr Colour in_cloud{0.78f, 0.79f, 0.81f, 1.0f};
// Visibility inside cloud.
inline constexpr double in_cloud_visibility_m = 30.0;

// **Rain seen from afar**: below the lowest deck's sides, where it rains, a
// shaft - an upright wall along the same outline, from the deck's base down
// past the lowest ground, the terrain hiding what is below it. Its alpha is
// what `shaft_depth_m` of rain hides of what is behind it, 1 - exp(-s d),
// for the rain's extinction s.
//
// The extinction is a power law in the rain's rate R, s = 0.3 R^0.63 per km,
// R in mm/h: within what Montero-Martinez and Garcia-Garcia (2025,
// Atmosfera 39, doi:10.20937/ATM.53491) give from Atlas (1953) and Miers
// (1983) for rain from mixed-phase (Bergeron) cloud, its coefficient 0.25 to
// 0.32 for widespread rain and its exponent 0.55 to 0.70. The rate is one for
// each intensity, a choice within the American Meteorological Society's
// bands (light under 2.5 mm/h, moderate to 7.6, heavy over): 1 mm/h light, 5
// moderate, 15 heavy. So rain's visibility, where 5% is left, is 10 km in
// light rain, 3.6 km in moderate and 1.8 km in heavy. Drizzle and snow have
// no shaft. The depth, 1,000 m, is a choice, standing for the rain between a
// shaft's near wall and its far one.
inline constexpr double shaft_depth_m = 1000.0;
// Per metre; nothing for drizzle, snow or none.
double rain_extinction_per_m(const world::Falling& falling);
double shaft_alpha(const world::Falling& falling);

// **Rain and snow seen as streaks and flakes as far as they can be.** Each
// streak or flake is drawn as a quad `width_m` across and `length_m` long,
// at `alpha`. Garg and Nayar (2007, *Vision and Rain*, IJCV 75, section 6.1)
// show that a drop projecting to less than a pixel changes the pixel by its
// share of it, falling as 1 / z with distance z (their Eq. 22), and that past
// where that is too small to see, what falls "only produce[s] aggregate
// scattering effects similar to fog" - the haze of the report's visibility,
// which is the visibility in what falls. So here each is drawn at least a
// pixel each way, its alpha thinned by as much as it is drawn larger, and
// the haze takes as much again as it takes of anything that far. It is drawn
// out to where that leaves under half a level of an 8-bit frame, against the
// greatest contrast, 1: `falling_reach_m`. Beyond, nothing it does is seen
// but the haze.
struct FallingLook {
    double speed_mps = 0.0;
    double length_m = 0.0;
    double width_m = 0.0;
    double alpha = 0.0;
    int count = 0; // in each 40 m box
};
FallingLook falling_look(const world::Falling& falling);
inline constexpr double falling_least_seen = 0.5 / 255.0;
// What of a streak's alpha is seen at `distance_m`, in a frame whose focal
// length is `focal_px` pixels, through a haze of `visibility_m`.
double falling_seen(double width_m, double length_m, double alpha, double focal_px,
                    double visibility_m, double distance_m);
// The farthest a streak is seen at falling_least_seen or more, to a millimetre.
double falling_reach_m(double width_m, double length_m, double alpha, double focal_px,
                       double visibility_m);

// What the last draw put out of what falls: how many streaks or flakes, how
// many of them beyond 20 m, the farthest, and the reach and focal length it
// was drawn for.
struct FallingDrawn {
    std::size_t count = 0;
    std::size_t beyond_box = 0;
    double farthest_m = 0.0;
    double reach_m = 0.0;
    double focal_px = 0.0;
};

// **The sky behind the haze, lit.** Beyond everything drawn the eye sees the
// clear sky through as much haze as lies within 4 km of it: of the sky's
// colour, t = exp(-ln 20 x 4,000 / `visibility_m`) is left, and the rest is
// the haze's, lit along each direction as the haze on the ground is
// (haze_light): of its light, haze_scattered times its sunlit is the sun's,
// scattered by the phase function, the rest the same from every side. Under
// cloud all of that is greyed towards the cloud's base by the lowest deck
// above's `cover`. So the Background's base is
//   (1 - cover) ((1 - t) (1 - f) haze + t sky) + cover cloud_base,
// and what it scatters (1 - cover) (1 - t) f haze, towards `haze.sun`.
// Before each channel is clamped at 1, it averages over every direction to
// the one colour the frame was cleared to before, since the phase function
// averages 1.
Background background_through(const Haze& haze, double visibility_m, double cover);

class Sky {
public:
    // The weather `metar` reports at `station`, its cloud drawn from `seed`
    // and drifting with `aloft`, or with the METAR's wind where that is null,
    // on `renderer`'s GPU.
    Sky(Renderer& renderer, const world::Metar& metar, const Station& station,
        std::uint64_t seed, const world::WindsAloft* aloft = nullptr);
    ~Sky();

    Sky(const Sky&) = delete;
    Sky& operator=(const Sky&) = delete;

    // Adds to `draws` what the weather shows from `camera` at simulation time
    // `time_s`: each deck's sides, opaque, then its sheets, farthest from the
    // eye's height first, then the rain shafts, then any rain or snow
    // falling round the eye. At an `opacity` under 1 - a
    // report's share of the air while it blends (SkyShare) - all of it is faded
    // by that, the sides translucent too.
    void draw(const Camera& camera, double time_s, std::vector<Draw>& draws,
              double opacity = 1.0);

    // The haze, and the colour behind everything, from where the camera is
    // at `time_s`: the sky seen through the haze within 4 km, greyed under
    // cloud as much as the lowest deck above covers it (background_through).
    Haze haze(const Camera& camera, double time_s) const;
    Background background(const Camera& camera, double time_s) const;

    // How far into cloud the camera is at `time_s`: 0 clear of it, 1 inside.
    double cloud_at(const Camera& camera, double time_s) const;

    // The cloud's density at `time_s` at the middle of the foot of each side
    // drawn within `within_m` of the station, found from where each is
    // drawn: about a half where the sides stand at the cloud's edge, as its
    // sheets show it.
    std::vector<double> side_densities(double time_s, double within_m) const;

    // What the last draw put out of what falls.
    const FallingDrawn& falling_drawn() const {
        return falling_drawn_;
    }

    // How deck `d` drifts.
    // Where its report is observed.
    const Station& station() const {
        return station_;
    }

    const world::Drift& drift(std::size_t d) const {
        return drifts_.at(d);
    }

private:
    // The haze, its colour greyed towards the cloud's base by what of the sun
    // the decks above shut out, or with `grey` false not: the background
    // greys by the lowest deck above itself.
    Haze haze_of(const Camera& camera, double time_s, bool grey) const;
    struct Sheet {
        MeshId mesh = 0;
        double height_m = 0.0; // above sea level
    };

    // The camera's place in the station's east-north-up frame, and its height
    // above sea level.
    world::Ecef local(const Camera& camera) const;
    double height(const Camera& camera) const;
    // Makes deck `d`'s texture of its pattern carried `east_m` and `north_m`,
    // and its sides where that pattern is the cloud's edge.
    void bake(std::size_t d, double east_m, double north_m);
    void make_sides(std::size_t d, const std::vector<double>& density);
    // How far a place, metres east and north of the station at `time_s`, is
    // inside deck `d`'s cloud from its edge (negative outside), from the
    // distance field made with its texture.
    double distance_in(std::size_t d, double east_m, double north_m, double time_s) const;
    // The same, at a place in the texture's own metres, as it was made.
    double distance_baked(std::size_t d, double east_m, double north_m) const;
    // Deck `d`'s sides as drawn at `time_s`: carried as its texture is.
    Draw sides_draw(std::size_t d, double time_s) const;

    Renderer& renderer_;
    Station station_;
    Placement frame_; // the station's, at its elevation
    double visibility_m_ = 0.0;
    double haze_top_m_ = 0.0;
    std::vector<world::CloudDeck> decks_;
    std::vector<world::CloudPattern> patterns_;
    std::vector<world::Drift> drifts_;
    std::vector<TextureId> textures_;
    // The top sheet's texture, where a deck is rounded: its cloud shrunk by
    // the dome's inset at the top. Otherwise no_texture, and the top sheet
    // takes the base's.
    std::vector<TextureId> top_textures_;
    // How far each texel of each deck's texture is inside its cloud from the
    // edge, metres, negative outside: the base's outline's distance field.
    std::vector<std::vector<float>> distances_;
    // How far each deck's texture has its pattern carried, east and north.
    std::vector<std::array<double, 2>> baked_;
    // Each deck's sides, base to top along its outline: none where it has
    // no edge within reach.
    std::vector<std::optional<MeshId>> sides_;
    // The middle of each side's foot, from its deck's base sheet's origin.
    std::vector<std::vector<world::Ecef>> side_middles_;
    // The rain shafts below the lowest deck's sides: none where nothing
    // falls, or it is not rain, or the deck has no edge within reach.
    std::optional<MeshId> shafts_;
    std::vector<Sheet> sheets_; // two to a deck, base first
    std::vector<Placement> placements_;
    world::Falling falling_;
    MeshId precipitation_ = 0;
    bool has_precipitation_ = false;
    FallingDrawn falling_drawn_;
};

// **The haze and the colour behind everything, of several skies at once**,
// each by its share, summing to 1: the extinctions (1 / visibility) and the
// colours summed by share - the background's base and what it scatters
// alike, towards the largest share's sun - and the haze's top too, as a
// height above sea level - each sky's is above its own station - given from
// the station with the largest share, whose frame it is.
struct SkyShare {
    Sky* sky = nullptr;
    double share = 0.0;
};
Haze mixed_haze(const std::vector<SkyShare>& skies, const Camera& camera, double time_s);
Background mixed_background(const std::vector<SkyShare>& skies, const Camera& camera,
                            double time_s);

} // namespace glideslope::gfx
