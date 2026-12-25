#pragma once

// Terrain drawn through Cesium Native.
//
// **Cesium Native chooses; this draws.** The terrain is a Cesium Native tileset:
// it decides which tiles a view needs - coarse far away, fine close by - loads
// them on worker threads, and keeps a cache. Its tiles are glTF models, and
// this is the glue that turns each into the renderer's meshes, uploads them on
// the main thread, and frees them when Cesium Native drops the tile.
//
// **The open-data terrain is made here, not fetched.** Cesium Native streams
// quantized-mesh terrain and 3D Tiles, and nothing serves the Copernicus DEM as
// either; so its tiles come from a loader that builds each one from the DEM
// (world/terrain_mesh.hpp): over the whole Earth, a quadtree in each of the
// DEM's whole-degree cells, every tile the same grid of cells, down to the
// DEM's own spacing, and nothing coarser than a cell; what is below the
// horizon is not asked for. A tile's geometric error is half its cell size. It is coloured by height and slope (gfx/terrain_colour.hpp), or
// draped with imagery - Cesium Native's raster overlays, each imagery tile a
// texture on the GPU - lit by the slope.

#include "gfx/cesium_log.hpp"
#include "gfx/renderer.hpp"
#include "gfx/scene.hpp"
#include "world/terrain_mesh.hpp"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace glideslope::gfx {

// Imagery to drape on the terrain: a Web Map Tile Service in latitude and
// longitude, its tiles fetched as the view needs them.
struct Imagery {
    std::string url; // a template: {Layer}, {Style}, {TileMatrixSet} and so on
    std::string layer;
    std::string style;
    std::string tile_matrix_set;
    std::string format;         // "image/jpeg"
    unsigned maximum_level = 0; // the finest level worth fetching
    std::string credit;         // shown wherever the imagery is
};

// The open imagery (REQUIREMENTS.md, section 9): EOX's Sentinel-2 cloudless
// mosaic of 2016, 10 m a pixel, under CC BY 4.0. See docs/ASSETS.md.
Imagery open_imagery();

// Where the terrain drawn comes from. The ground the aircraft meets is never
// any of these: collision terrain is always the open DEM, so that the server
// and every client agree on where the ground is (CLAUDE.md). A visual provider
// may disagree with it, and by how much is measured, not assumed.
enum class Provider {
    open,   // the Copernicus DEM with the open imagery: no key, always there
    ion,    // Cesium ion's world terrain, with the user's own token
    google, // Google's Photorealistic 3D Tiles, through ion or a Google key
};

// Every provider, in the order --terrain lists them.
const std::vector<Provider>& every_provider();
std::string_view name_of(Provider provider);
std::optional<Provider> provider_named(std::string_view name);
std::string provider_names();

// Why a provider cannot be used now, or empty if it can: a provider needing a
// key the user has not given says so rather than failing.
std::string why_not(Provider provider, const std::string& ion_token,
                    const std::string& google_key);

// **The most the open terrain's tiles hold**, in bytes, before those out of
// the view are let go: Cesium Native's cache, which counts each tile's model
// and its imagery. The view's own tiles are kept whatever they come to.
inline constexpr long long terrain_cached_bytes = 256LL * 1024 * 1024;

struct TerrainOptions {
    // Where the terrain comes from, and the user's own keys for it. A key is
    // never in the repository: platform/paths.hpp reads it at run time.
    Provider provider = Provider::open;
    std::string ion_token;
    std::string google_key;
    // Imagery draped on it, lit by the terrain's slope; without, the terrain
    // is tinted by height instead.
    std::optional<Imagery> imagery;
    // Where Cesium Native keeps what it fetches between runs, as the fetched
    // data's own caching headers allow; empty for nowhere.
    std::filesystem::path cache_file;
    // How many pixels a tile's shape may be out on screen before finer tiles
    // are drawn in its place.
    double maximum_screen_space_error = 4.0;
    // Cesium Native's worker threads.
    int worker_threads = 4;
    // The open terrain's bound on what its tiles hold (terrain_cached_bytes);
    // smaller for a test that would see them let go.
    long long cached_bytes = terrain_cached_bytes;
    // The seconds spent so far fetching the DEM's files over the network,
    // which the heights are read from; for a shot's wait to say (wait_said).
    // Empty for none known.
    std::function<double()> dem_fetched_s;
    // **Heights for a tile coarser than the DEM**, open-data terrain only:
    // called as `heights` is, with the tile's spacing between its vertices
    // in degrees of latitude, so a coarse tile may be built from the DEM's
    // overviews rather than every block of the full resolution
    // (world::Dem::coarse_height_above_geoid). Empty: `heights` at every
    // spacing.
    std::function<world::GroundHeight(double latitude_deg, double longitude_deg,
                                      double spacing_deg)>
        coarse_heights;
    // **For a test: Cesium Native's wedge built every run.** The imagery's
    // fetches deeper than the shallowest asked for are held until the root
    // tile's imagery has failed and been settled on, so that a finer tile's
    // failing lands beneath it - which wedges it (see give_up_wedged_imagery)
    // - rather than only when the refusals happen to land in that order.
    // Whatever order Cesium Native asks in, and never held for ever.
    bool test_imagery_coarsest_first = false;
    // **For that test: the open terrain drawn over one whole-degree cell
    // alone**, its south and west, as the terrain screen drew before the
    // terrain covered the Earth. The hold is for one root's imagery: over
    // several cells each cell's coarsest is its own root, at levels of their
    // own, and one held behind another's never settled.
    std::optional<std::pair<int, int>> test_only_cell;
    // **For a test of that hold**: with it, the imagery's first fetches are
    // gathered until no more come and then asked for out of order - a
    // level-0 fetch first, coarser than the root tile's, and the rest deepest
    // first. Taking the first to be the root's, the hold once let nothing go
    // (CI's macOS, run 40743161009).
    bool test_imagery_out_of_order = false;
    // **For a test: the imagery's refusals answered late** - the topmost
    // tiles' let fail, every other tile's held until the shot's wait for its
    // tiles is at 100% without them - as a loaded machine's refusals came,
    // and a shot drew coarser than without imagery (CI's Linux release).
    bool test_imagery_late = false;
};

inline constexpr int terrain_tile_cells = 32;

// The most of a frame, in milliseconds, the open terrain spends finishing
// tiles that arrived - a soft limit, Cesium Native's: past it, the rest
// wait for the next frame.
inline constexpr double terrain_main_thread_ms = 5.0;

// The finest spacing the terrain is built at, in degrees of latitude: the
// DEM's.
inline constexpr double terrain_finest_spacing_deg = 1.0 / 3600.0;

class TerrainTiles {
public:
    // Terrain over the whole Earth, drawn by `renderer`, with heights from
    // `heights` - called on worker threads, never two calls at once - for the
    // open provider.
    TerrainTiles(Renderer& renderer, const TerrainOptions& options,
                 world::HeightSource heights);
    ~TerrainTiles();

    TerrainTiles(const TerrainTiles&) = delete;
    TerrainTiles& operator=(const TerrainTiles&) = delete;

    // The tiles `camera` needs on a frame `width` by `height` pixels, to draw.
    // Loads what it can without waiting - or, when `complete`, every tile the
    // view needs, waiting for them all, so that the same view draws the same
    // terrain every time.
    std::vector<Draw> update(const Camera& camera, int width, int height,
                             bool complete);

    struct Counts {
        std::size_t drawn = 0;   // tiles in the last update
        std::size_t loaded = 0;  // tiles Cesium Native holds loaded
        std::size_t deepest = 0; // the deepest level drawn
        std::size_t failed = 0;  // tiles that could not be made, ever
        std::size_t skipped = 0; // glTF primitives that could not be drawn, ever
        // With imagery, tiles drawn in the last update with none on them yet,
        // for no reason known.
        std::size_t without_imagery = 0;
        // With imagery, tiles drawn in the last update whose imagery could
        // not be fetched: on the DEM's colours, as without imagery.
        std::size_t imagery_failed = 0;
        // What Cesium Native holds loaded, in bytes (TerrainOptions::cached_bytes).
        std::size_t bytes = 0;
        // Tiles made ready to draw and since let go, ever.
        std::size_t let_go = 0;
        // The open provider's: the level of the tile drawn in the last update
        // where the middle of the view meets the ground - the ellipsoid - 0
        // a whole-degree cell; none if none was, or the view meets none.
        std::optional<std::size_t> at_centre;
        // How much of what the last update's view needs is loaded, in percent,
        // as Cesium Native counts it.
        float load_progress = 0.0f;
    };
    Counts counts() const;

    // **Where the last shot's wait for its terrain went** (an update with
    // `complete`), in one line to be printed: how long it took and in how
    // many passes; the fetches answered, and by the network; the DEM's files
    // fetched; tiles built from the DEM, meshed and put on the GPU; imagery
    // taken to pixels; the workers' time; and the last few things to arrive.
    // Empty before the first such wait.
    std::string wait_said() const;

    // What must be on screen wherever this terrain is drawn: the provider's
    // attribution, in plain text. Cesium Native collects it as each tile
    // loads - Cesium ion's and Google's terms are met by showing it - and the
    // open provider's notices are its data's own. It grows as tiles arrive,
    // so it is asked for every frame.
    std::vector<std::string> credits() const;

    // Which provider this is drawing.
    Provider provider() const;

    // The height of the drawn surface above the ellipsoid at each place, in
    // metres, or nothing where the provider has no surface there.
    //
    // **This is the terrain that is seen, not the terrain that is flown.**
    // What an aircraft meets is always the open DEM, so that a server and
    // every client agree on where the ground is; a visual provider may put
    // its surface somewhere else, and how far is what this measures. It
    // loads whatever tiles it needs to answer, so it is slow and is not for
    // a frame.
    std::vector<std::optional<double>> heights_at(
        const std::vector<world::Geodetic>& places);

private:
    // With TerrainOptions::test_imagery_coarsest_first, lets the held
    // imagery fetches go once the root tile's imagery has failed.
    void let_held_imagery_go();

    // With TerrainOptions::test_imagery_late, lets the held imagery fetches
    // go once the wait for the tiles is `loaded` but for the `in_flight`
    // imagery, and says so; otherwise they go only at HeldImagery's backstop.
    void let_late_imagery_go(bool loaded, std::size_t in_flight);

    // Takes the open imagery off the terrain, for good, if Cesium Native has
    // wedged it - a tile's imagery failed beneath an ancestor's that failed
    // first, so that it can never be drawn - and says so. Whether it did.
    bool give_up_wedged_imagery();

    // A shot's wait for its terrain begun, and said (wait_said).
    void begin_the_wait();
    void say_the_wait(long long passes);

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace glideslope::gfx
