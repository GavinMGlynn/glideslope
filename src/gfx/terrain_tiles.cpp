#include "gfx/terrain_tiles.hpp"

#include "platform/http.hpp"
#include "world/json.hpp"

#include "gfx/cesium_cache.hpp"
#include "gfx/fetches.hpp"
#include "gfx/terrain_colour.hpp"
#include "platform/paths.hpp"
#include "platform/stop.hpp"

#include <Cesium3DTilesContent/registerAllTileContentTypes.h>
#include <Cesium3DTilesSelection/BoundingVolume.h>
#include <Cesium3DTilesSelection/IPrepareRendererResources.h>
#include <Cesium3DTilesSelection/ITileExcluder.h>
#include <Cesium3DTilesSelection/Tile.h>
#include <Cesium3DTilesSelection/TileContent.h>
#include <Cesium3DTilesSelection/TileLoadResult.h>
#include <Cesium3DTilesSelection/TileRefine.h>
#include <Cesium3DTilesSelection/SampleHeightResult.h>
#include <Cesium3DTilesSelection/Tileset.h>
#include <Cesium3DTilesSelection/TilesetContentLoader.h>
#include <Cesium3DTilesSelection/TilesetExternals.h>
#include <Cesium3DTilesSelection/TilesetOptions.h>
#include <Cesium3DTilesSelection/ViewState.h>
#include <Cesium3DTilesSelection/ViewUpdateResult.h>
#include <CesiumAsync/AsyncSystem.h>
#include <CesiumRasterOverlays/BingMapsRasterOverlay.h>
#include <CesiumAsync/HttpHeaders.h>
#include <CesiumAsync/IAssetAccessor.h>
#include <CesiumAsync/IAssetRequest.h>
#include <CesiumAsync/IAssetResponse.h>
#include <CesiumAsync/ITaskProcessor.h>
#include <CesiumGeometry/Axis.h>
#include <CesiumGeometry/QuadtreeTileID.h>
#include <CesiumGeospatial/BoundingRegion.h>
#include <CesiumGeospatial/Cartographic.h>
#include <CesiumGeospatial/Ellipsoid.h>
#include <CesiumGeospatial/GeographicProjection.h>
#include <CesiumGeospatial/GlobeRectangle.h>
#include <CesiumGltf/Accessor.h>
#include <CesiumGltf/AccessorView.h>
#include <CesiumGltf/Buffer.h>
#include <CesiumGltf/BufferView.h>
#include <CesiumGltf/MeshPrimitive.h>
#include <CesiumGltf/Model.h>
#include <CesiumGltfContent/GltfUtilities.h>
#include <CesiumImage/ImageAsset.h>
#include <CesiumRasterOverlays/RasterOverlay.h>
#include <CesiumRasterOverlays/RasterOverlayTile.h>
#include <CesiumRasterOverlays/WebMapTileServiceRasterOverlay.h>
#include <CesiumUtility/CreditSystem.h>
#include <CesiumUtility/IntrusivePointer.h>
#include <CesiumUtility/JsonValue.h>

#include <spdlog/spdlog.h>

#include <glm/ext/matrix_double4x4.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/ext/vector_double3.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_set>
#include <utility>
#include <variant>

namespace glideslope::gfx {

namespace {

// **Nothing reads a tile's content until its readers are registered.**
// Cesium Native keeps a table of converters - glTF, B3DM, PNTS, composite -
// looked up by the first bytes of what arrives, and
// registerAllTileContentTypes() is what fills it. Without it a tileset whose
// tiles are glTF loads every one of them and draws none: not knowing what a
// body is, it falls back to reading it as an external tileset, and 441
// perfectly good glTF binaries came back as "Error when parsing JSON
// content, error code Invalid value. at byte offset 0".
//
// The open provider never needed it - it builds its glTF here - and neither
// does Cesium ion's quantized mesh, which has a reader of its own. Google's
// Photorealistic 3D Tiles are the first thing here that arrives as glTF.
void register_tile_readers() {
    static const bool done = [] {
        Cesium3DTilesContent::registerAllTileContentTypes();
        return true;
    }();
    (void)done;
}

} // namespace

namespace {

using Cesium3DTilesSelection::Tile;
using Cesium3DTilesSelection::TileChildrenResult;
using Cesium3DTilesSelection::TileLoadInput;
using Cesium3DTilesSelection::TileLoadResult;
using Cesium3DTilesSelection::TileLoadResultState;
using CesiumGeometry::QuadtreeTileID;
using CesiumGeospatial::BoundingRegion;
using CesiumGeospatial::Ellipsoid;
using CesiumGeospatial::GlobeRectangle;

constexpr double metres_per_degree_of_latitude = 111320.0;
constexpr int deepest_possible_level = 24;

// **Where a shot's wait for its terrain goes** (TerrainTiles::wait_said):
// every step a tile takes between being asked for and being drawable,
// counted and timed as it happens, on whichever thread does it. Summed
// times on worker threads overlap; the wait's own is wall-clock.
struct WaitTimes {
    using clock = std::chrono::steady_clock;
    // Every fetch Cesium Native made, from its asking to its answer, the
    // cache's included; and of them, those the network answered.
    std::atomic<long long> asked{0};
    std::atomic<long long> asked_ns{0};
    std::atomic<long long> network{0};
    std::atomic<long long> network_ns{0};
    std::atomic<long long> longest_network_ns{0};
    // Tiles made from the DEM, on a worker - its files read, inflated and
    // meshed - and the time each waited for the one before it to finish.
    std::atomic<long long> built{0};
    std::atomic<long long> built_ns{0};
    std::atomic<long long> built_queued_ns{0};
    // A tile's glTF taken to the renderer's meshes, on a worker.
    std::atomic<long long> meshed{0};
    std::atomic<long long> meshed_ns{0};
    // An imagery tile, decoded by Cesium Native, taken to RGBA on a worker.
    std::atomic<long long> pixels{0};
    std::atomic<long long> pixels_ns{0};
    // Meshes and textures put on the GPU, on the main thread.
    std::atomic<long long> uploaded{0};
    std::atomic<long long> uploaded_ns{0};
    // The worker pool's threads busy at anything: the above, and Cesium
    // Native's own decoding.
    std::atomic<long long> workers_ns{0};

    // The last few things to arrive, and when.
    std::mutex mutex;
    std::deque<std::pair<clock::time_point, std::string>> last;
    static constexpr std::size_t kept = 4;

    void arrived(std::string what) {
        const auto now = clock::now();
        const std::lock_guard lock(mutex);
        last.emplace_back(now, std::move(what));
        while (last.size() > kept) {
            last.pop_front();
        }
    }

    static long long since_ns(clock::time_point from) {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(clock::now() - from)
            .count();
    }
    static void most(std::atomic<long long>& to, long long value) {
        long long was = to.load();
        while (value > was && !to.compare_exchange_weak(was, value)) {
        }
    }
};

// WaitTimes' figures at one moment, to be taken from those at another.
struct WaitFigures {
    long long asked = 0, asked_ns = 0, network = 0, network_ns = 0;
    long long built = 0, built_ns = 0, built_queued_ns = 0;
    long long meshed = 0, meshed_ns = 0, pixels = 0, pixels_ns = 0;
    long long uploaded = 0, uploaded_ns = 0, workers_ns = 0;

    static WaitFigures of(const WaitTimes& t) {
        return {t.asked.load(),     t.asked_ns.load(),   t.network.load(),
                t.network_ns.load(), t.built.load(),      t.built_ns.load(),
                t.built_queued_ns.load(), t.meshed.load(), t.meshed_ns.load(),
                t.pixels.load(),    t.pixels_ns.load(),  t.uploaded.load(),
                t.uploaded_ns.load(), t.workers_ns.load()};
    }
    WaitFigures since(const WaitFigures& b) const {
        return {asked - b.asked,       asked_ns - b.asked_ns,
                network - b.network,   network_ns - b.network_ns,
                built - b.built,       built_ns - b.built_ns,
                built_queued_ns - b.built_queued_ns,
                meshed - b.meshed,     meshed_ns - b.meshed_ns,
                pixels - b.pixels,     pixels_ns - b.pixels_ns,
                uploaded - b.uploaded, uploaded_ns - b.uploaded_ns,
                workers_ns - b.workers_ns};
    }
};

// A fetch's URL as it may be said: without its query - which for some
// providers carries a key or a session - and only the last parts of its path.
std::string fetch_named(const std::string& url) {
    const std::string path = url.substr(0, url.find('?'));
    std::size_t from = path.size();
    for (int parts = 0; parts < 4 && from != std::string::npos && from > 0; ++parts) {
        from = path.rfind('/', from - 1);
    }
    return from == std::string::npos || from == 0 ? path : "..." + path.substr(from);
}

// Another accessor's fetches, timed from their asking to their answer into
// `times`: as `network`, the platform's own, beneath the cache.
class TimingAccessor final : public CesiumAsync::IAssetAccessor {
public:
    TimingAccessor(std::shared_ptr<CesiumAsync::IAssetAccessor> inner,
                   std::shared_ptr<WaitTimes> times, bool network)
        : inner_(std::move(inner)), times_(std::move(times)), network_(network) {}

    CesiumAsync::Future<std::shared_ptr<CesiumAsync::IAssetRequest>>
    get(const CesiumAsync::AsyncSystem& async, const std::string& url,
        const std::vector<THeader>& headers) override {
        return timed(url, inner_->get(async, url, headers));
    }

    CesiumAsync::Future<std::shared_ptr<CesiumAsync::IAssetRequest>>
    request(const CesiumAsync::AsyncSystem& async, const std::string& verb,
            const std::string& url, const std::vector<THeader>& headers,
            const std::span<const std::byte>& body) override {
        return timed(url, inner_->request(async, verb, url, headers, body));
    }

    void tick() noexcept override {
        inner_->tick();
    }

private:
    CesiumAsync::Future<std::shared_ptr<CesiumAsync::IAssetRequest>>
    timed(const std::string& url,
          CesiumAsync::Future<std::shared_ptr<CesiumAsync::IAssetRequest>>&& answer) {
        const auto asked = WaitTimes::clock::now();
        const auto done = [times = times_, network = network_, asked, url]() {
            const long long ns = WaitTimes::since_ns(asked);
            if (network) {
                ++times->network;
                times->network_ns += ns;
                WaitTimes::most(times->longest_network_ns, ns);
                times->arrived("fetched " + fetch_named(url));
            } else {
                ++times->asked;
                times->asked_ns += ns;
            }
        };
        return std::move(answer)
            .thenImmediately(
                [done](std::shared_ptr<CesiumAsync::IAssetRequest>&& request) {
                    done();
                    return std::move(request);
                })
            .catchImmediately([done](std::exception&& e)
                                  -> std::shared_ptr<CesiumAsync::IAssetRequest> {
                done();
                throw std::runtime_error(e.what());
            });
    }

    std::shared_ptr<CesiumAsync::IAssetAccessor> inner_;
    std::shared_ptr<WaitTimes> times_;
    bool network_ = false;
};

// Cesium Native's tasks, on a fixed set of threads.
class WorkerPool final : public CesiumAsync::ITaskProcessor {
public:
    WorkerPool(int threads, std::shared_ptr<WaitTimes> times) : times_(std::move(times)) {
        for (int i = 0; i < std::max(1, threads); ++i) {
            threads_.emplace_back([this] { run(); });
        }
    }

    ~WorkerPool() override {
        stop();
    }

    // Finishes the tasks queued and running, and joins the threads. Cesium
    // Native's pending work holds the pool as long as it lives, so without this
    // its threads could outlive the terrain - and, still downloading, run into
    // the process's exit as it tears down the libraries under them.
    void stop() {
        {
            const std::lock_guard lock(mutex_);
            stopping_ = true;
        }
        wake_.notify_all();
        for (std::thread& t : threads_) {
            if (t.joinable()) {
                t.join();
            }
        }
    }

    // Whether nothing is queued or running.
    bool idle() {
        const std::lock_guard lock(mutex_);
        return tasks_.empty() && running_ == 0;
    }

    void startTask(std::function<void()> task) override {
        {
            const std::lock_guard lock(mutex_);
            tasks_.push_back(std::move(task));
        }
        wake_.notify_one();
    }

private:
    // Runs tasks until told to stop, finishing any still queued first.
    void run() {
        for (;;) {
            std::function<void()> task;
            {
                std::unique_lock lock(mutex_);
                wake_.wait(lock, [this] { return stopping_ || !tasks_.empty(); });
                if (tasks_.empty()) {
                    return;
                }
                task = std::move(tasks_.front());
                tasks_.pop_front();
                ++running_;
            }
            const auto began = WaitTimes::clock::now();
            task();
            times_->workers_ns += WaitTimes::since_ns(began);
            // Whatever the task queued for the main thread is queued by now.
            const std::lock_guard lock(mutex_);
            --running_;
        }
    }

    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> tasks_;
    std::vector<std::thread> threads_;
    int running_ = 0;
    bool stopping_ = false;
    std::shared_ptr<WaitTimes> times_;
};

// Another accessor's requests, counted from their asking to their answer -
// the cache's own thread included, which the worker pool does not see - so the
// terrain can wait out what is in flight before it stops its workers.
class CountingAccessor final : public CesiumAsync::IAssetAccessor {
public:
    CountingAccessor(std::shared_ptr<CesiumAsync::IAssetAccessor> inner,
                     std::shared_ptr<std::atomic<int>> in_flight)
        : inner_(std::move(inner)), in_flight_(std::move(in_flight)) {}

    CesiumAsync::Future<std::shared_ptr<CesiumAsync::IAssetRequest>>
    get(const CesiumAsync::AsyncSystem& async, const std::string& url,
        const std::vector<THeader>& headers) override {
        return counted(inner_->get(async, url, headers));
    }

    CesiumAsync::Future<std::shared_ptr<CesiumAsync::IAssetRequest>>
    request(const CesiumAsync::AsyncSystem& async, const std::string& verb,
            const std::string& url, const std::vector<THeader>& headers,
            const std::span<const std::byte>& body) override {
        return counted(inner_->request(async, verb, url, headers, body));
    }

    void tick() noexcept override {
        inner_->tick();
    }

private:
    CesiumAsync::Future<std::shared_ptr<CesiumAsync::IAssetRequest>>
    counted(CesiumAsync::Future<std::shared_ptr<CesiumAsync::IAssetRequest>>&& answer) {
        ++*in_flight_;
        // Counted down on a worker, which the pool counts as running until what
        // follows the answer is queued: the terrain never sees neither.
        return std::move(answer)
            .thenInWorkerThread(
                [n = in_flight_](
                    std::shared_ptr<CesiumAsync::IAssetRequest>&& request) {
                    --*n;
                    return std::move(request);
                })
            .catchImmediately([n = in_flight_](std::exception&& e)
                                  -> std::shared_ptr<CesiumAsync::IAssetRequest> {
                --*n;
                throw std::runtime_error(e.what());
            });
    }

    std::shared_ptr<CesiumAsync::IAssetAccessor> inner_;
    std::shared_ptr<std::atomic<int>> in_flight_;
};

// **For a test: the imagery's finer fetches held until the root tile's
// imagery has failed and been settled on**
// (TerrainOptions::test_imagery_coarsest_first). Cesium Native wedges a tile
// whose imagery fails beneath an ancestor already settled on failed imagery
// (imagery_wedged); whether that happens, every fetch refused, was the order
// the refusals happened to land in, and on CI's Linux one run in some it did
// not (run 40649190581). Held like this, the finer tiles' failures land after
// the root's has settled, and the wedge is built every run.
//
// **Whatever order Cesium Native asks in.** A fetch is the imagery's when its
// URL begins with `prefix`, followed by its level, row and column. Taking the
// first such fetch to be the root's, as this once did, held nothing coarser
// than it: on CI's macOS (run 40743161009) the first was at level 9, the
// root's never settled, nothing was let go and the shot never ended. Now a
// fetch is held when it is deeper than the shallowest seen so far - unless it
// is the parent of one let through, which is the fall-back Cesium Native asks
// for when that one fails: a chain of fall-backs, once started, runs to its
// end. What is held goes (TerrainTiles::let_held_imagery_go) all at once when
// the root's imagery has settled; a level at a time, coarsest first, when
// everything else has stood still - the root's may be among the held; and
// all at once, said so, once the first imagery fetch was asked for `longest`
// ago, a backstop the test fails on. Nothing waits on them for ever.
//
// **Stood still** is an event, not a time: no request in flight anywhere
// (the held are not requests yet), Cesium Native's workers idle, and none
// of the hold's own let through unanswered, at `still_for` looks running,
// each after a whole pass of loading and updating. Nothing is then left to
// move the root's imagery on but what is held. A wait for quiet on the
// clock would release early on a slow machine, before a fall-back was asked.
struct HeldImagery {
    using Clock = std::chrono::steady_clock;
    // Looks running at which everything else has stood still.
    static constexpr int still_for = 2;
    // The first imagery fetch this long ago, everything goes: the backstop.
    static constexpr std::chrono::seconds longest{120};

    struct Fetch {
        long level = -1;
        long row = -1;
        long column = -1;
    };
    struct Held {
        Fetch fetch;
        std::function<void()> go;
    };

    std::string prefix;
    // **For a test of this hold, its fetches asked for out of order**
    // (TerrainOptions::test_imagery_out_of_order): the imagery's first
    // fetches gathered, unanswered, until everything else stands still; then
    // a level-0 fetch of the hold's own asked for before any of them - a
    // fetch coarser than the root's, first, which the hold that took the
    // first to be the root's held the root's own behind, and so never let
    // anything go - and then the gathered, deepest first.
    bool out_of_order = false;
    // **For a test: refusals that come late** (TerrainOptions::test_imagery_late).
    // Held as above, but not let go when the root's imagery has failed:
    // only once the shot's wait for its tiles is at 100% without them
    // (TerrainTiles::let_late_imagery_go), or at the backstop. Every fetch
    // refused, a tile whose own imagery is still in flight is unrenderable
    // - no ancestor's loaded to stand in - and its parent is drawn; Cesium
    // Native's progress counts neither it, in no load queue with its content
    // loaded, nor its imagery, which is no drawn tile's. The shot was taken
    // so, and drew coarser than without imagery, on CI's loaded Linux
    // release runners (runs 40733120388, 40811196271). Here it is so every
    // run: the first fetches are gathered until the root tile's imagery has
    // been asked for and everything else has stood still since, those at the
    // shallowest level - the root's - go, and every other tile's imagery is
    // held in flight.
    bool late = false;
    // The level-0 fetch, made when the first is gathered.
    std::function<void()> stranger;

    std::mutex mutex;
    bool open = false;
    std::optional<long> shallowest;
    std::vector<Held> held;
    std::vector<Held> gathered;
    bool gathering = true;
    // The fetches let through while holding, as "level/row/column", so that
    // their fall-backs are let through too.
    std::unordered_set<std::string> let_through;
    // Of those, how many are not yet answered.
    int in_flight = 0;
    // When the first imagery fetch was asked for, gathered or not.
    std::optional<Clock::time_point> first_asked;
    // Looks running at which everything else stood still.
    int still = 0;
    // With late: whether the root tile's imagery has been seen asked for.
    bool root_seen = false;

    // The level, row and column of an imagery fetch; level -1 for anything
    // else.
    Fetch fetch_of(const std::string& url) const {
        Fetch fetch;
        if (url.compare(0, prefix.size(), prefix) != 0) {
            return fetch;
        }
        long numbers[3] = {-1, -1, -1};
        std::size_t at = prefix.size();
        for (std::size_t n = 0; n < 3; ++n) {
            if (n > 0) {
                if (at >= url.size() || url[at] != '/') {
                    break;
                }
                ++at;
            }
            if (at >= url.size() || std::isdigit(static_cast<unsigned char>(url[at])) == 0) {
                break;
            }
            long value = 0;
            for (; at < url.size() && std::isdigit(static_cast<unsigned char>(url[at])) != 0;
                 ++at) {
                value = value * 10 + (url[at] - '0');
            }
            numbers[n] = value;
        }
        fetch.level = numbers[0];
        fetch.row = numbers[1];
        fetch.column = numbers[2];
        return fetch;
    }

    static std::string key_of(const Fetch& fetch) {
        return std::to_string(fetch.level) + "/" + std::to_string(fetch.row) + "/" +
               std::to_string(fetch.column);
    }

    // Under the lock: whether `fetch` is the parent of one let through - its
    // fall-back, asked for when that one failed.
    bool falls_back_from_one_let_through(const Fetch& fetch) const {
        if (fetch.row < 0 || fetch.column < 0) {
            return false;
        }
        for (long row = fetch.row * 2; row < fetch.row * 2 + 2; ++row) {
            for (long column = fetch.column * 2; column < fetch.column * 2 + 2; ++column) {
                if (let_through.contains(key_of({fetch.level + 1, row, column}))) {
                    return true;
                }
            }
        }
        return false;
    }

    // Under the lock, while holding: whether `fetch` is held. One let through
    // is in flight until answered().
    bool hold_locked(const Fetch& fetch) {
        if (!shallowest || fetch.level < *shallowest) {
            shallowest = fetch.level;
        }
        if (fetch.level > *shallowest && !falls_back_from_one_let_through(fetch)) {
            return true;
        }
        let_through.insert(key_of(fetch));
        ++in_flight;
        return false;
    }

    void answered() {
        const std::lock_guard<std::mutex> lock(mutex);
        --in_flight;
    }

    bool holding() {
        const std::lock_guard<std::mutex> lock(mutex);
        return !open;
    }

    // With late: the root tile's imagery seen asked for. The first time,
    // the looks at which everything stood still count again from none.
    void root_asked() {
        const std::lock_guard<std::mutex> lock(mutex);
        if (!root_seen) {
            root_seen = true;
            still = 0;
        }
    }

    bool root_was_asked() {
        const std::lock_guard<std::mutex> lock(mutex);
        return root_seen;
    }

    // One look: whether everything else has stood still for `still_for`
    // looks running. `idle` is no request in flight and the workers idle.
    bool stood_still(bool idle) {
        const std::lock_guard<std::mutex> lock(mutex);
        still = idle && in_flight == 0 ? still + 1 : 0;
        return still >= still_for;
    }

    // With out_of_order, once everything else has stood still: the level-0
    // fetch, and then those gathered, deepest first, are asked for, to be
    // held or let through as any other.
    void ask_gathered() {
        std::vector<Held> ask;
        std::function<void()> first;
        {
            const std::lock_guard<std::mutex> lock(mutex);
            if (!gathering || gathered.empty()) {
                return;
            }
            gathering = false;
            still = 0;
            ask.swap(gathered);
            first.swap(stranger);
        }
        std::stable_sort(ask.begin(), ask.end(), [](const Held& a, const Held& b) {
            return a.fetch.level > b.fetch.level;
        });
        std::fprintf(stderr,
                     "glideslope: the imagery's first %zu fetches, gathered for a test, "
                     "are asked for out of order: a level-0 fetch first, then deepest "
                     "first, from level %ld\n",
                     ask.size(), ask.front().fetch.level);
        if (first) {
            first();
        }
        for (auto& fetch : ask) {
            fetch.go();
        }
    }

    // With late, once everything else has stood still: the gathered at the
    // shallowest level - the topmost tiles' imagery - are let through, and
    // their fall-backs with them, so that those tiles' imagery fails and is
    // settled on; the rest are held, to go at the shot's wait.
    void ask_shallowest_gathered() {
        std::vector<Held> go;
        long level = -1;
        std::size_t kept = 0;
        {
            const std::lock_guard<std::mutex> lock(mutex);
            if (!gathering || gathered.empty()) {
                return;
            }
            gathering = false;
            still = 0;
            level = gathered.front().fetch.level;
            for (const auto& g : gathered) {
                level = std::min(level, g.fetch.level);
            }
            shallowest = level;
            for (auto& g : gathered) {
                if (g.fetch.level == level) {
                    go.push_back(std::move(g));
                } else {
                    held.push_back(std::move(g));
                }
            }
            gathered.clear();
            kept = held.size();
        }
        std::fprintf(stderr,
                     "glideslope: the imagery's first fetches, gathered for a test: %zu at "
                     "level %ld go, %zu deeper are held\n",
                     go.size(), level, kept);
        // Each asks again, and is let through: no deeper than the shallowest.
        for (auto& fetch : go) {
            fetch.go();
        }
    }

    // Whether the first imagery fetch was asked for `longest` ago.
    bool held_too_long() {
        const std::lock_guard<std::mutex> lock(mutex);
        return first_asked && Clock::now() - *first_asked >= longest;
    }

    // Once everything else has stood still, the coarsest level held goes,
    // and is returned; -1 when nothing goes.
    long let_coarsest_go() {
        std::vector<Held> go;
        long level = -1;
        {
            const std::lock_guard<std::mutex> lock(mutex);
            if (open || held.empty() || !gathered.empty()) {
                return -1;
            }
            still = 0;
            level = held.front().fetch.level;
            for (const auto& h : held) {
                level = std::min(level, h.fetch.level);
            }
            std::vector<Held> keep;
            for (auto& h : held) {
                if (h.fetch.level == level) {
                    // Let through now, so that its fall-backs are too.
                    let_through.insert(key_of(h.fetch));
                    ++in_flight;
                    go.push_back(std::move(h));
                } else {
                    keep.push_back(std::move(h));
                }
            }
            held.swap(keep);
        }
        for (auto& fetch : go) {
            fetch.go();
        }
        return level;
    }

    // Every fetch held or gathered goes now, and every one asked for from
    // here on. Returns how many were held.
    std::size_t let_go() {
        std::vector<Held> go;
        {
            const std::lock_guard<std::mutex> lock(mutex);
            open = true;
            stranger = nullptr;
            go.swap(gathered);
            // Each held is counted in flight until answered, as any let
            // through; the gathered are counted when asked for.
            in_flight += static_cast<int>(held.size());
            for (auto& h : held) {
                go.push_back(std::move(h));
            }
            held.clear();
        }
        for (auto& fetch : go) {
            fetch.go();
        }
        return go.size();
    }
};

class CoarsestFirstAccessor final : public CesiumAsync::IAssetAccessor {
public:
    using Request = std::shared_ptr<CesiumAsync::IAssetRequest>;
    using Answer = CesiumAsync::Future<Request>;

    CoarsestFirstAccessor(std::shared_ptr<CesiumAsync::IAssetAccessor> next,
                          std::shared_ptr<HeldImagery> held)
        : next_(std::move(next)), held_(std::move(held)) {}

    Answer get(const CesiumAsync::AsyncSystem& async, const std::string& url,
               const std::vector<THeader>& headers) override {
        return ask(next_, held_, async, url, headers);
    }

    Answer request(const CesiumAsync::AsyncSystem& async, const std::string& verb,
                   const std::string& url, const std::vector<THeader>& headers,
                   const std::span<const std::byte>& body) override {
        return next_->request(async, verb, url, headers, body);
    }

    void tick() noexcept override {
        next_->tick();
    }

private:
    // A fetch gathered, held, let through, or - not the imagery's, or asked
    // for once everything has gone - passed on.
    static Answer ask(const std::shared_ptr<CesiumAsync::IAssetAccessor>& next,
                      const std::shared_ptr<HeldImagery>& held,
                      const CesiumAsync::AsyncSystem& async, const std::string& url,
                      const std::vector<THeader>& headers) {
        const HeldImagery::Fetch fetch = held->fetch_of(url);
        if (fetch.level < 0) {
            return next->get(async, url, headers);
        }
        bool open = false;
        {
            const std::lock_guard<std::mutex> lock(held->mutex);
            open = held->open;
            // The backstop counts from the first imagery fetch, gathered
            // ones too.
            if (!open && !held->first_asked) {
                held->first_asked = HeldImagery::Clock::now();
            }
            const bool gather =
                !open && (held->out_of_order || held->late) && held->gathering;
            if (gather || (!open && held->hold_locked(fetch))) {
                auto promise = async.createPromise<Request>();
                std::function<void()> go;
                if (gather) {
                    if (held->out_of_order && held->gathered.empty() && fetch.row >= 0 &&
                        fetch.column >= 0) {
                        // The level-0 tile above the first, its answer
                        // waited on by nothing.
                        const std::string suffix =
                            url.substr(held->prefix.size() + HeldImagery::key_of(fetch).size());
                        const std::string coarsest =
                            held->prefix +
                            HeldImagery::key_of(
                                {0, fetch.row >> fetch.level, fetch.column >> fetch.level}) +
                            suffix;
                        held->stranger = [next, held, async, coarsest, headers]() {
                            static_cast<void>(ask(next, held, async, coarsest, headers));
                        };
                    }
                    go = [next, held, async, url, headers, promise]() {
                        pipe(ask(next, held, async, url, headers), promise);
                    };
                    held->gathered.push_back({fetch, std::move(go)});
                } else {
                    // Counted in flight from when it goes until answered.
                    go = [next, held, async, url, headers, promise]() {
                        pipe(counted(next->get(async, url, headers), held), promise);
                    };
                    held->held.push_back({fetch, std::move(go)});
                }
                return promise.getFuture();
            }
        }
        if (open) {
            return next->get(async, url, headers);
        }
        return counted(next->get(async, url, headers), held);
    }

    // A fetch let through, counted in flight until it is answered.
    static Answer counted(Answer&& answer, const std::shared_ptr<HeldImagery>& held) {
        return std::move(answer)
            .thenImmediately([held](Request&& request) {
                held->answered();
                return std::move(request);
            })
            .catchImmediately([held](std::exception&& e) -> Request {
                held->answered();
                throw std::runtime_error(e.what());
            });
    }

    static void pipe(Answer&& answer, const CesiumAsync::Promise<Request>& promise) {
        std::move(answer)
            .thenImmediately([promise](Request&& request) {
                promise.resolve(std::move(request));
            })
            .catchImmediately([promise](std::exception&& e) {
                promise.reject(std::runtime_error(e.what()));
            });
    }

    std::shared_ptr<CesiumAsync::IAssetAccessor> next_;
    std::shared_ptr<HeldImagery> held_;
};

// Cesium Native's requests, through the platform's HTTPS. Plain GETs only:
// nothing drawn yet needs a request header or a body, and a request that asks
// for either fails rather than going out without them.
// Puts a bearer token on every request to one place, and touches no other.
// A token is a secret: it goes only to the host that issued it, so that a
// tileset naming a URL elsewhere cannot make it leak.
class AuthorisingAccessor final : public CesiumAsync::IAssetAccessor {
public:
    AuthorisingAccessor(std::shared_ptr<CesiumAsync::IAssetAccessor> next,
                        std::string prefix, std::string token)
        : next_(std::move(next)), prefix_(std::move(prefix)),
          token_(std::move(token)) {}

    CesiumAsync::Future<std::shared_ptr<CesiumAsync::IAssetRequest>>
    get(const CesiumAsync::AsyncSystem& async, const std::string& url,
        const std::vector<THeader>& headers) override {
        return next_->get(async, url, with_token(url, headers));
    }

    CesiumAsync::Future<std::shared_ptr<CesiumAsync::IAssetRequest>>
    request(const CesiumAsync::AsyncSystem& async, const std::string& verb,
            const std::string& url, const std::vector<THeader>& headers,
            const std::span<const std::byte>& body) override {
        return next_->request(async, verb, url, with_token(url, headers), body);
    }

    void tick() noexcept override {
        next_->tick();
    }

private:
    std::vector<THeader> with_token(const std::string& url,
                                    const std::vector<THeader>& headers) const {
        std::vector<THeader> out = headers;
        if (url.rfind(prefix_, 0) != 0) {
            return out; // somewhere else: it gets nothing of ours
        }
        for (const auto& [name, value] : out) {
            if (name == "Authorization") {
                return out; // already carried
            }
        }
        out.emplace_back("Authorization", "Bearer " + token_);
        return out;
    }

    std::shared_ptr<CesiumAsync::IAssetAccessor> next_;
    std::string prefix_;
    std::string token_;
};

// Puts a query onto every request to one place, and touches no other.
//
// Google's Photorealistic 3D Tiles are reached by a URL carrying a session
// and a key, and the child tiles it names carry neither: they are paths
// alone. Every request for one has to carry them again, and Cesium Native
// v0.64.0 has no loader that does it - so this does, for that host and no
// other, and only where the request does not already say them.
class QueryAccessor final : public CesiumAsync::IAssetAccessor {
public:
    QueryAccessor(std::shared_ptr<CesiumAsync::IAssetAccessor> next,
                  std::string prefix, std::string query)
        : next_(std::move(next)), prefix_(std::move(prefix)),
          query_(std::move(query)) {}

    CesiumAsync::Future<std::shared_ptr<CesiumAsync::IAssetRequest>>
    get(const CesiumAsync::AsyncSystem& async, const std::string& url,
        const std::vector<THeader>& headers) override {
        return next_->get(async, with_query(url), headers);
    }

    CesiumAsync::Future<std::shared_ptr<CesiumAsync::IAssetRequest>>
    request(const CesiumAsync::AsyncSystem& async, const std::string& verb,
            const std::string& url, const std::vector<THeader>& headers,
            const std::span<const std::byte>& body) override {
        return next_->request(async, verb, with_query(url), headers, body);
    }

    void tick() noexcept override {
        next_->tick();
    }

private:
    std::string with_query(const std::string& url) const {
        if (query_.empty() || url.rfind(prefix_, 0) != 0) {
            return url; // somewhere else: it is left alone
        }
        // **Each parameter on its own.** Google's child tiles carry a session
        // of their own and no key, and its root carries a key and no session,
        // so neither "it already has a query" nor "it already has a session"
        // says whether the key is there. Taking either for an answer is a
        // 403: what is missing is added, what is there stands.
        std::string out = url;
        std::size_t at = 0;
        while (at < query_.size()) {
            const std::size_t amp = query_.find('&', at);
            const std::string one =
                query_.substr(at, amp == std::string::npos ? amp : amp - at);
            at = amp == std::string::npos ? query_.size() : amp + 1;
            const std::size_t equals = one.find('=');
            if (equals == std::string::npos || one.empty()) {
                continue;
            }
            const std::string name = one.substr(0, equals + 1); // with its '='
            const std::size_t question = out.find('?');
            bool already = false;
            if (question != std::string::npos) {
                // As the whole query, the first parameter, or a later one.
                already = out.compare(question + 1, name.size(), name) == 0 ||
                          out.find("&" + name, question) != std::string::npos;
            }
            if (already) {
                continue;
            }
            out += (question == std::string::npos ? "?" : "&") + one;
        }
        return out;
    }

    std::shared_ptr<CesiumAsync::IAssetAccessor> next_;
    std::string prefix_;
    std::string query_;
};

// Appends `values` to the model's one buffer as a new buffer view and accessor,
// and returns the accessor's index.
template <typename T>
int32_t add_accessor(CesiumGltf::Model& model, const std::vector<T>& values,
                     int32_t component_type, const std::string& type, int64_t count,
                     int32_t target) {
    std::vector<std::byte>& data = model.buffers[0].cesium.data;
    // glTF wants every view aligned to four bytes.
    while (data.size() % 4 != 0) {
        data.push_back(std::byte{0});
    }
    const std::size_t offset = data.size();
    const std::size_t bytes = values.size() * sizeof(T);
    data.resize(offset + bytes);
    std::memcpy(data.data() + offset, values.data(), bytes);
    model.buffers[0].byteLength = static_cast<int64_t>(data.size());

    CesiumGltf::BufferView& view = model.bufferViews.emplace_back();
    view.buffer = 0;
    view.byteOffset = static_cast<int64_t>(offset);
    view.byteLength = static_cast<int64_t>(bytes);
    view.target = target;

    CesiumGltf::Accessor& accessor = model.accessors.emplace_back();
    accessor.bufferView = static_cast<int32_t>(model.bufferViews.size() - 1);
    accessor.componentType = component_type;
    accessor.type = type;
    accessor.count = count;
    return static_cast<int32_t>(model.accessors.size() - 1);
}

// The glTF attribute a tile's DEM colours are kept in beside its imagery's
// light: an application's own, so beginning with an underscore.
constexpr const char* dem_colour_attribute = "_DEM_COLOUR";

// A terrain mesh as a glTF model, its positions relative to the mesh's origin
// - the tile's transform - and each vertex coloured.
//
// **With imagery, the DEM's colours go too**, as `_DEM_COLOUR`: COLOR_0 is
// then the slope's light alone, for the imagery to be multiplied by, and a
// tile whose imagery cannot be fetched is drawn on these instead of the
// light's bare grey.
CesiumGltf::Model terrain_model(const world::TerrainMesh& mesh, bool imagery) {
    CesiumGltf::Model model;
    model.asset.version = "2.0";
    model.extras["gltfUpAxis"] =
        CesiumUtility::JsonValue(static_cast<int64_t>(CesiumGeometry::Axis::Z));
    model.buffers.emplace_back();
    model.materials.emplace_back();

    std::vector<glm::vec4> colours;
    colours.reserve(mesh.positions.size());
    std::vector<glm::vec4> dem_colours;
    for (std::size_t v = 0; v < mesh.positions.size(); ++v) {
        const auto& p = mesh.positions[v];
        const world::Geodetic g =
            world::to_geodetic({mesh.origin.x + static_cast<double>(p[0]),
                                mesh.origin.y + static_cast<double>(p[1]),
                                mesh.origin.z + static_cast<double>(p[2])});
        const auto& n = mesh.normals[v];
        const world::Ecef normal{static_cast<double>(n[0]), static_cast<double>(n[1]),
                                 static_cast<double>(n[2])};
        const world::Ecef up = up_at(g.latitude_deg, g.longitude_deg);
        const auto c = terrain_colour(
            static_cast<double>(mesh.heights_above_sea_level[v]), normal, up);
        if (imagery) {
            const auto light = static_cast<float>(terrain_light(normal, up));
            colours.emplace_back(light, light, light, 1.0f);
            dem_colours.emplace_back(c[0], c[1], c[2], c[3]);
        } else {
            colours.emplace_back(c[0], c[1], c[2], c[3]);
        }
    }

    const auto vertices = static_cast<int64_t>(mesh.positions.size());
    CesiumGltf::MeshPrimitive& primitive =
        model.meshes.emplace_back().primitives.emplace_back();
    primitive.mode = CesiumGltf::MeshPrimitive::Mode::TRIANGLES;
    primitive.material = 0;
    const int32_t positions =
        add_accessor(model, mesh.positions, CesiumGltf::Accessor::ComponentType::FLOAT,
                     CesiumGltf::Accessor::Type::VEC3, vertices,
                     CesiumGltf::BufferView::Target::ARRAY_BUFFER);
    // glTF requires a position accessor's bounds.
    std::array<double, 3> low{1e300, 1e300, 1e300};
    std::array<double, 3> high{-1e300, -1e300, -1e300};
    for (const auto& p : mesh.positions) {
        for (std::size_t k = 0; k < 3; ++k) {
            low[k] = std::min(low[k], static_cast<double>(p[k]));
            high[k] = std::max(high[k], static_cast<double>(p[k]));
        }
    }
    model.accessors[static_cast<std::size_t>(positions)].min = {low[0], low[1], low[2]};
    model.accessors[static_cast<std::size_t>(positions)].max = {high[0], high[1],
                                                                high[2]};
    primitive.attributes["POSITION"] = positions;
    primitive.attributes["COLOR_0"] =
        add_accessor(model, colours, CesiumGltf::Accessor::ComponentType::FLOAT,
                     CesiumGltf::Accessor::Type::VEC4, vertices,
                     CesiumGltf::BufferView::Target::ARRAY_BUFFER);
    if (imagery) {
        primitive.attributes[dem_colour_attribute] =
            add_accessor(model, dem_colours, CesiumGltf::Accessor::ComponentType::FLOAT,
                         CesiumGltf::Accessor::Type::VEC4, vertices,
                         CesiumGltf::BufferView::Target::ARRAY_BUFFER);
    }
    primitive.indices = add_accessor(
        model, mesh.indices, CesiumGltf::Accessor::ComponentType::UNSIGNED_INT,
        CesiumGltf::Accessor::Type::SCALAR, static_cast<int64_t>(mesh.indices.size()),
        CesiumGltf::BufferView::Target::ELEMENT_ARRAY_BUFFER);

    model.nodes.emplace_back().mesh = 0;
    model.scenes.emplace_back().nodes.push_back(0);
    model.scene = 0;
    return model;
}

// **Tiles the eye cannot see over the horizon, never asked for.** Cesium
// Native culls what is outside the view's frustum, and nothing behind the
// Earth's curve; over the whole Earth that is every cell out to the edge of
// the frustum. A tile is excluded - neither loaded nor drawn - when no point of
// it, at the highest its bounds allow, can be seen past an Earth shrunk by
// `below_m`, which is under any ground there is: the Dead Sea's shore is 430 m
// below sea level, and no sea is more than about 106 m below the ellipsoid.
//
// **Exact, as an ellipsoid's occlusion is**: scaled by its semi-axes, the
// shrunk ellipsoid is the unit sphere and straight lines stay straight, so a
// point of scaled radius q is seen from an eye of scaled radius e exactly when
// the angle between them is within acos(1/e) + acos(1/q). The tile's nearest
// direction is found on the unit sphere over its rectangle, its latitudes
// made reduced ones, which is where a point on the surface lies scaled; a
// point raised along its normal lies off that by less than `slack_rad`.
class HorizonExcluder final : public Cesium3DTilesSelection::ITileExcluder {
public:
    static constexpr double below_m = 1000.0;
    static constexpr double slack_rad = 2e-3;

    // Where the eye is, before each update; none, nothing excluded.
    void look_from(std::optional<world::Ecef> eye) {
        eye_ = eye;
    }

    bool shouldExclude(const Tile& tile) const noexcept override {
        if (!eye_) {
            return false;
        }
        const auto* region = std::get_if<BoundingRegion>(&tile.getBoundingVolume());
        if (region == nullptr) {
            return false;
        }
        return !seen(*eye_, region->getRectangle(), region->getMaximumHeight());
    }

    // Whether any point of `rectangle`, `highest_m` above the ellipsoid, can be
    // seen from `eye` past the shrunk Earth.
    static bool seen(const world::Ecef& eye, const GlobeRectangle& rectangle,
                     double highest_m) {
        const double a = Ellipsoid::WGS84.getRadii().x - below_m;
        const double b = Ellipsoid::WGS84.getRadii().z - below_m;
        const glm::dvec3 scaled(eye.x / a, eye.y / a, eye.z / b);
        const double e = glm::length(scaled);
        if (e <= 1.0) {
            return true; // under the shrunk Earth: say nothing
        }
        const double q = (Ellipsoid::WGS84.getRadii().x + std::max(highest_m, 0.0)) / b;
        const double reach = std::acos(1.0 / e) + std::acos(1.0 / q) + slack_rad;
        // The eye's direction, scaled: its reduced latitude and longitude.
        const double eye_beta = std::atan2(scaled.z, std::hypot(scaled.x, scaled.y));
        const double eye_lambda = std::atan2(scaled.y, scaled.x);
        const double ratio = b / a;
        const auto reduced = [ratio](double latitude_rad) {
            return std::atan(ratio * std::tan(latitude_rad));
        };
        const double south = reduced(rectangle.getSouth());
        const double north = reduced(rectangle.getNorth());
        return nearest_angle(eye_beta, eye_lambda, south, north, rectangle.getWest(),
                             rectangle.getEast()) <= reach;
    }

    // The least angle on the unit sphere between the direction at
    // (`beta`, `lambda`) and any in [south, north] by [west, east], in
    // radians; west to east may cross 180 degrees.
    static double nearest_angle(double beta, double lambda, double south, double north,
                                double west, double east) {
        constexpr double pi = 3.14159265358979323846;
        const auto wrap = [](double x) { // into (-pi, pi]
            x = std::fmod(x + pi, 2.0 * pi);
            return (x <= 0.0 ? x + 2.0 * pi : x) - pi;
        };
        double width = east - west;
        if (width < 0.0) {
            width += 2.0 * pi;
        }
        double from_west = lambda - west;
        from_west = std::fmod(from_west, 2.0 * pi);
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
        double best = pi;
        // Along a parallel, nearest where the longitude is: inside, or at the
        // nearer edge.
        const double nearest_lambda =
            across ? lambda
                   : (std::abs(wrap(lambda - west)) <= std::abs(wrap(lambda - east)) ? west
                                                                                      : east);
        best = std::min({best, angle(south, nearest_lambda), angle(north, nearest_lambda)});
        // Along each meridian edge, nearest at tan(b) = tan(beta) / cos(dl),
        // kept to the edge; past a quarter turn away, at one of its ends.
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

private:
    std::optional<world::Ecef> eye_;
};

// The open-data terrain over the whole Earth: a tile for each whole-degree
// cell of the DEM, a quadtree in each down to the DEM's own spacing, every
// tile built from the DEM.
//
// **Nothing coarser than a cell is drawn.** A tile wider than a cell would be
// built from every cell beneath it - a hemisphere's from some three hundred
// cells' overviews, 300 KB each - and nothing serves the DEM coarser: it is
// read, not converted or hosted (REQUIREMENTS 4.1). So above the cells there
// are only empty tiles - the Earth, and its 10-degree squares - refined
// whatever the view; a cell's own tile is coarse enough from some 400 km on a
// frame 1,080 rows high. What is below the horizon is never asked for
// (HorizonExcluder), so the cells loaded are those the eye can see.
class DemLoader final : public Cesium3DTilesSelection::TilesetContentLoader {
public:
    DemLoader(world::HeightSource heights,
              decltype(TerrainOptions::coarse_heights) coarse_heights, bool imagery,
              std::optional<std::pair<int, int>> only_cell,
              std::atomic<std::size_t>& failures, std::shared_ptr<WaitTimes> times)
        : heights_(std::move(heights)), coarse_heights_(std::move(coarse_heights)),
          imagery_(imagery), only_cell_(only_cell), failures_(failures),
          times_(std::move(times)) {
        while (leaf_level_ < deepest_possible_level &&
               1.0 / std::ldexp(1.0, static_cast<int>(leaf_level_)) / terrain_tile_cells >
                   terrain_finest_spacing_deg * 1.0000001) {
            ++leaf_level_;
        }
    }

    // The Earth, empty: its children are the 10-degree squares.
    std::unique_ptr<Tile> make_root() {
        auto root = std::make_unique<Tile>(this, std::string(earth),
                                           Cesium3DTilesSelection::TileEmptyContent{});
        make_empty(*root, {-90.0, -180.0, 90.0, 180.0});
        return root;
    }

    // A cell's tile, or one beneath it, its heights as loose as the Earth's
    // until it is loaded.
    Tile make_tile(const QuadtreeTileID& id, double lowest_m, double highest_m) {
        const world::GeoRectangle r = rectangle(id);
        Tile tile(this);
        tile.setTileID(id);
        tile.setRefine(Cesium3DTilesSelection::TileRefine::Replace);
        const world::Ecef origin = world::to_ecef(
            {(r.south_deg + r.north_deg) / 2, (r.west_deg + r.east_deg) / 2, 0.0});
        tile.setTransform(
            glm::translate(glm::dmat4(1.0), glm::dvec3(origin.x, origin.y, origin.z)));
        tile.setBoundingVolume(
            BoundingRegion(globe(r), lowest_m, highest_m, Ellipsoid::WGS84));
        tile.setGeometricError(id.level >= leaf_level_
                                   ? 0.0
                                   : 0.5 * (r.north_deg - r.south_deg) /
                                         terrain_tile_cells *
                                         metres_per_degree_of_latitude);
        return tile;
    }

    CesiumAsync::Future<TileLoadResult>
    loadTileContent(const TileLoadInput& input) override {
        const auto* id = std::get_if<QuadtreeTileID>(&input.tile.getTileID());
        if (id == nullptr) {
            // The Earth or a 10-degree square, unloaded and asked for again:
            // empty, as it was made.
            if (std::holds_alternative<std::string>(input.tile.getTileID())) {
                TileLoadResult empty{Cesium3DTilesSelection::TileEmptyContent{},
                                     CesiumGeometry::Axis::Z,
                                     std::nullopt,
                                     std::nullopt,
                                     std::nullopt,
                                     input.pAssetAccessor,
                                     nullptr,
                                     {},
                                     TileLoadResultState::Success,
                                     Ellipsoid::WGS84};
                return input.asyncSystem.createResolvedFuture(std::move(empty));
            }
            return input.asyncSystem.createResolvedFuture(
                TileLoadResult::createFailedResult(input.pAssetAccessor, nullptr));
        }
        const world::GeoRectangle r = rectangle(*id);
        const double cell_m = (r.north_deg - r.south_deg) / terrain_tile_cells *
                              metres_per_degree_of_latitude;
        // Deep enough to cover what a tile a level coarser can differ by.
        const double skirt_m = std::max(20.0, 2.0 * cell_m);
        const std::string named = "built tile " + std::to_string(id->level) + "/" +
                                  std::to_string(id->x) + "/" + std::to_string(id->y);
        return input.asyncSystem.runInWorkerThread([this, r, skirt_m, named,
                                                    accessor = input.pAssetAccessor]() {
            try {
                world::TerrainMesh mesh;
                {
                    const auto queued = WaitTimes::clock::now();
                    const std::lock_guard lock(mutex_);
                    const auto began = WaitTimes::clock::now();
                    times_->built_queued_ns +=
                        std::chrono::duration_cast<std::chrono::nanoseconds>(began - queued)
                            .count();
                    // A tile finer than the DEM's own spacing reads the
                    // full resolution whichever way it is asked.
                    const double spacing_deg =
                        (r.north_deg - r.south_deg) / terrain_tile_cells;
                    const world::HeightSource heights =
                        coarse_heights_
                            ? world::HeightSource([this,
                                                   spacing_deg](double latitude_deg,
                                                                double longitude_deg) {
                                  return coarse_heights_(latitude_deg, longitude_deg,
                                                         spacing_deg);
                              })
                            : heights_;
                    mesh = world::make_terrain_mesh(r, terrain_tile_cells, skirt_m,
                                                    heights);
                    ++times_->built;
                    times_->built_ns += WaitTimes::since_ns(began);
                }
                times_->arrived(named);
                TileLoadResult result{terrain_model(mesh, imagery_),
                                      CesiumGeometry::Axis::Z,
                                      BoundingRegion(globe(r), mesh.minimum_height_m,
                                                     mesh.maximum_height_m,
                                                     Ellipsoid::WGS84),
                                      std::nullopt,
                                      std::nullopt,
                                      accessor,
                                      nullptr,
                                      {},
                                      TileLoadResultState::Success,
                                      Ellipsoid::WGS84};
                return result;
            } catch (const std::exception& e) {
                ++failures_;
                std::fprintf(stderr, "glideslope: a terrain tile failed: %s\n",
                             e.what());
                return TileLoadResult::createFailedResult(accessor, nullptr);
            }
        });
    }

    TileChildrenResult createTileChildren(const Tile& tile,
                                          const Ellipsoid& /*ellipsoid*/) override {
        std::vector<Tile> children;
        if (const auto* named = std::get_if<std::string>(&tile.getTileID())) {
            if (*named == earth) {
                // The 10-degree squares, south to north, west to east. **Made
                // where they stay**: a tile with empty content holds a
                // reference to itself, and one moved from lets its own go
                // into the tileset's unload queue - a temporary, on the stack
                // (AddressSanitizer). So reserved whole, and built in place.
                children.reserve(18 * 36);
                for (int south = -90; south < 90; south += square_deg) {
                    for (int west = -180; west < 180; west += square_deg) {
                        children.emplace_back(this, square_named(south, west),
                                              Cesium3DTilesSelection::TileEmptyContent{});
                        make_empty(children.back(),
                                   {static_cast<double>(south), static_cast<double>(west),
                                    static_cast<double>(south + square_deg),
                                    static_cast<double>(west + square_deg)});
                    }
                }
                return {std::move(children), TileLoadResultState::Success};
            }
            const std::optional<std::pair<int, int>> square = square_of(*named);
            if (!square) {
                return {{}, TileLoadResultState::Failed};
            }
            // A square's cells, each the root of a quadtree.
            children.reserve(square_deg * square_deg);
            for (int dy = 0; dy < square_deg; ++dy) {
                for (int dx = 0; dx < square_deg; ++dx) {
                    if (only_cell_ && *only_cell_ != std::pair{square->first + dy,
                                                               square->second + dx}) {
                        continue; // for a test, one cell alone
                    }
                    children.push_back(make_tile(
                        QuadtreeTileID(0, static_cast<uint32_t>(square->second + dx + 180),
                                       static_cast<uint32_t>(square->first + dy + 90)),
                        -1000.0, 9000.0));
                }
            }
            return {std::move(children), TileLoadResultState::Success};
        }
        const auto* id = std::get_if<QuadtreeTileID>(&tile.getTileID());
        if (id == nullptr) {
            return {{}, TileLoadResultState::Failed};
        }
        if (id->level >= leaf_level_) {
            return {{}, TileLoadResultState::Success};
        }
        // Children start inside the parent's heights, with room for what its
        // coarser grid missed; each is tightened when it loads.
        double lowest = -1000.0;
        double highest = 9000.0;
        if (const auto* region =
                std::get_if<BoundingRegion>(&tile.getBoundingVolume())) {
            lowest = region->getMinimumHeight() - 250.0;
            highest = region->getMaximumHeight() + 250.0;
        }
        children.reserve(4);
        for (uint32_t dy = 0; dy < 2; ++dy) {
            for (uint32_t dx = 0; dx < 2; ++dx) {
                children.push_back(make_tile(
                    QuadtreeTileID(id->level + 1, id->x * 2 + dx, id->y * 2 + dy),
                    lowest, highest));
            }
        }
        return {std::move(children), TileLoadResultState::Success};
    }

    // A tile's rectangle: its cell's, `x` degrees east of 180 W and `y` north
    // of the South Pole, halved `level` times; on whole degrees exactly.
    static world::GeoRectangle rectangle(const QuadtreeTileID& id) {
        const double n = std::ldexp(1.0, static_cast<int>(id.level));
        return {-90.0 + static_cast<double>(id.y) / n,
                -180.0 + static_cast<double>(id.x) / n,
                -90.0 + static_cast<double>(id.y + 1) / n,
                -180.0 + static_cast<double>(id.x + 1) / n};
    }

private:
    static constexpr std::string_view earth = "earth";
    static constexpr int square_deg = 10;

    static std::string square_named(int south, int west) {
        return "square " + std::to_string(south) + " " + std::to_string(west);
    }
    static std::optional<std::pair<int, int>> square_of(const std::string& named) {
        constexpr std::string_view prefix = "square ";
        if (named.rfind(prefix, 0) != 0) {
            return std::nullopt;
        }
        const char* at = named.data() + prefix.size();
        const char* end = named.data() + named.size();
        int south = 0;
        int west = 0;
        auto [after_south, south_error] = std::from_chars(at, end, south);
        if (south_error != std::errc{} || after_south == end || *after_south != ' ') {
            return std::nullopt;
        }
        auto [after_west, west_error] = std::from_chars(after_south + 1, end, west);
        if (west_error != std::errc{} || after_west != end) {
            return std::nullopt;
        }
        return std::pair{south, west};
    }

    // An empty tile, made over `r`: always refined, never drawn.
    static void make_empty(Tile& tile, const world::GeoRectangle& r) {
        tile.setRefine(Cesium3DTilesSelection::TileRefine::Replace);
        tile.setBoundingVolume(BoundingRegion(globe(r), -1000.0, 9000.0, Ellipsoid::WGS84));
        tile.setGeometricError(1e9);
        tile.setUnconditionallyRefine();
    }

    static GlobeRectangle globe(const world::GeoRectangle& r) {
        return GlobeRectangle::fromDegrees(r.west_deg, r.south_deg, r.east_deg,
                                           r.north_deg);
    }

    world::HeightSource heights_;
    decltype(TerrainOptions::coarse_heights) coarse_heights_;
    bool imagery_ = false;
    std::optional<std::pair<int, int>> only_cell_;
    std::atomic<std::size_t>& failures_;
    std::shared_ptr<WaitTimes> times_;
    std::mutex mutex_;
    uint32_t leaf_level_ = 0;
};

// What a tile's glTF becomes: the renderer's meshes, placed.
// A picture ready for the GPU: an imagery tile's, or one out of a glTF.
struct RasterPixels {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
};

struct LoadedTile {
    std::vector<std::pair<Mesh, Placement>> meshes;
    // **A tile's own textures, where it has them.** The open provider's
    // tiles are coloured per vertex and Cesium ion's are draped with imagery,
    // so neither needs these; Google's Photorealistic 3D Tiles carry their
    // pictures inside their glTF, and without them they draw white. One
    // entry per mesh above: which of `images` it uses, or -1 for none.
    std::vector<int> mesh_image;
    std::vector<RasterPixels> images;
    // **The open terrain's meshes again on the DEM's colours**, where it is
    // draped with imagery: drawn instead if the imagery cannot be fetched.
    std::vector<std::pair<Mesh, Placement>> dem_meshes;
};

struct DrawnTile {
    std::vector<Draw> draws;
    std::vector<TextureId> textures; // the tile's own, to free with it
    bool imagery = false;            // an imagery tile is attached
    // The tile on the DEM's colours, for when its imagery could not be
    // fetched: kept here until it is first wanted, and only then put on the
    // GPU, so that imagery that arrives costs no second mesh there. Kept on
    // the CPU even once imagery is attached - about 70 kB a tile - because
    // the imagery can still be given up whole (`give_up_wedged_imagery`),
    // taking it off tiles that had it.
    std::vector<std::pair<Mesh, Placement>> dem_meshes;
    std::vector<Draw> dem_draws;
};

struct RasterTexture {
    TextureId texture = no_texture;
};

// A decoded picture to RGBA, whatever it arrived as. Nothing but eight bits
// a channel with three or four of them is taken: anything else is a picture
// this does not know how to put on the GPU, and is drawn untextured rather
// than wrongly.
bool rgba_from_image(const CesiumImage::ImageAsset& image, RasterPixels& out) {
    if (image.bytesPerChannel != 1 ||
        (image.channels != 3 && image.channels != 4) || image.width <= 0 ||
        image.height <= 0) {
        return false;
    }
    out.width = image.width;
    out.height = image.height;
    const auto count = static_cast<std::size_t>(image.width) *
                       static_cast<std::size_t>(image.height);
    const auto channels = static_cast<std::size_t>(image.channels);
    if (image.pixelData.size() < count * channels) {
        return false;
    }
    out.rgba.resize(count * 4);
    for (std::size_t i = 0; i < count; ++i) {
        for (std::size_t c = 0; c < 3; ++c) {
            out.rgba[i * 4 + c] =
                static_cast<std::uint8_t>(image.pixelData[i * channels + c]);
        }
        out.rgba[i * 4 + 3] =
            channels == 4
                ? static_cast<std::uint8_t>(image.pixelData[i * channels + 3])
                : 255;
    }
    return true;
}

// Which of a glTF's images a primitive's base colour comes from, or -1.
int base_colour_image(const CesiumGltf::Model& gltf,
                      const CesiumGltf::MeshPrimitive& primitive) {
    if (primitive.material < 0 ||
        static_cast<std::size_t>(primitive.material) >= gltf.materials.size()) {
        return -1;
    }
    const auto& pbr =
        gltf.materials[static_cast<std::size_t>(primitive.material)]
            .pbrMetallicRoughness;
    if (!pbr || !pbr->baseColorTexture) {
        return -1;
    }
    const int32_t which = pbr->baseColorTexture->index;
    if (which < 0 || static_cast<std::size_t>(which) >= gltf.textures.size()) {
        return -1;
    }
    const int32_t source = gltf.textures[static_cast<std::size_t>(which)].source;
    if (source < 0 || static_cast<std::size_t>(source) >= gltf.images.size()) {
        return -1;
    }
    return source;
}

// Reads a vertex colour accessor of any type glTF allows into linear RGBA.
bool read_colours(const CesiumGltf::Model& model, int32_t accessor,
                  std::vector<Vertex>& vertices) {
    using CesiumGltf::AccessorView;
    using CesiumGltf::AccessorViewStatus;
    const auto fill = [&](const auto& view, float scale, bool alpha) {
        if (view.status() != AccessorViewStatus::Valid ||
            static_cast<std::size_t>(view.size()) != vertices.size()) {
            return false;
        }
        for (std::size_t i = 0; i < vertices.size(); ++i) {
            const auto& c = view[static_cast<int64_t>(i)];
            vertices[i].colour = {static_cast<float>(c[0]) * scale,
                                  static_cast<float>(c[1]) * scale,
                                  static_cast<float>(c[2]) * scale,
                                  alpha ? static_cast<float>(c[3]) * scale : 1.0f};
        }
        return true;
    };
    const CesiumGltf::Accessor& a =
        model.accessors.at(static_cast<std::size_t>(accessor));
    const bool vec4 = a.type == CesiumGltf::Accessor::Type::VEC4;
    switch (a.componentType) {
    case CesiumGltf::Accessor::ComponentType::FLOAT:
        return vec4 ? fill(AccessorView<glm::vec4>(model, accessor), 1.0f, true)
                    : fill(AccessorView<glm::vec3>(model, accessor), 1.0f, false);
    case CesiumGltf::Accessor::ComponentType::UNSIGNED_BYTE:
        return vec4 ? fill(AccessorView<glm::u8vec4>(model, accessor), 1.0f / 255, true)
                    : fill(AccessorView<glm::u8vec3>(model, accessor), 1.0f / 255,
                           false);
    case CesiumGltf::Accessor::ComponentType::UNSIGNED_SHORT:
        return vec4 ? fill(AccessorView<glm::u16vec4>(model, accessor), 1.0f / 65535,
                           true)
                    : fill(AccessorView<glm::u16vec3>(model, accessor), 1.0f / 65535,
                           false);
    default: return false;
    }
}

bool read_indices(const CesiumGltf::Model& model, int32_t accessor,
                  std::vector<std::uint32_t>& indices) {
    using CesiumGltf::AccessorView;
    using CesiumGltf::AccessorViewStatus;
    const auto fill = [&](const auto& view) {
        if (view.status() != AccessorViewStatus::Valid) {
            return false;
        }
        indices.resize(static_cast<std::size_t>(view.size()));
        for (int64_t i = 0; i < view.size(); ++i) {
            indices[static_cast<std::size_t>(i)] = static_cast<std::uint32_t>(view[i]);
        }
        return true;
    };
    switch (model.accessors.at(static_cast<std::size_t>(accessor)).componentType) {
    case CesiumGltf::Accessor::ComponentType::UNSIGNED_BYTE:
        return fill(AccessorView<std::uint8_t>(model, accessor));
    case CesiumGltf::Accessor::ComponentType::UNSIGNED_SHORT:
        return fill(AccessorView<std::uint16_t>(model, accessor));
    case CesiumGltf::Accessor::ComponentType::UNSIGNED_INT:
        return fill(AccessorView<std::uint32_t>(model, accessor));
    default: return false;
    }
}

// Every triangle primitive of a glTF model as a mesh placed on the Earth.
// Primitives this cannot read - not triangles, positions not floats - are
// skipped and counted.
void meshes_from_model(CesiumGltf::Model& model, const glm::dmat4& tile_transform,
                       LoadedTile& out, std::size_t& skipped) {
    glm::dmat4 root =
        CesiumGltfContent::GltfUtilities::applyRtcCenter(model, tile_transform);
    root = CesiumGltfContent::GltfUtilities::applyGltfUpAxisTransform(model, root);
    model.forEachPrimitiveInScene(-1, [&](CesiumGltf::Model& gltf, CesiumGltf::Node&,
                                          CesiumGltf::Mesh&,
                                          CesiumGltf::MeshPrimitive& primitive,
                                          const glm::dmat4& node) {
        const auto position = primitive.attributes.find("POSITION");
        if (primitive.mode != CesiumGltf::MeshPrimitive::Mode::TRIANGLES ||
            position == primitive.attributes.end()) {
            ++skipped;
            return;
        }
        const CesiumGltf::AccessorView<glm::vec3> positions(gltf, position->second);
        if (positions.status() != CesiumGltf::AccessorViewStatus::Valid) {
            ++skipped;
            return;
        }
        Mesh mesh;
        mesh.vertices.resize(static_cast<std::size_t>(positions.size()));
        for (int64_t i = 0; i < positions.size(); ++i) {
            const glm::vec3 p = positions[i];
            mesh.vertices[static_cast<std::size_t>(i)] = {{p.x, p.y, p.z},
                                                          {0.8f, 0.8f, 0.8f, 1.0f}};
        }
        // Imagery's texture coordinates, which Cesium Native adds to a tile's
        // glTF for each raster overlay; the terrain has one.
        const auto overlay = primitive.attributes.find("_CESIUMOVERLAY_0");
        if (overlay != primitive.attributes.end()) {
            const CesiumGltf::AccessorView<glm::vec2> uvs(gltf, overlay->second);
            if (uvs.status() == CesiumGltf::AccessorViewStatus::Valid &&
                uvs.size() == positions.size()) {
                for (int64_t i = 0; i < uvs.size(); ++i) {
                    const glm::vec2 uv = uvs[i];
                    mesh.vertices[static_cast<std::size_t>(i)].uv = {uv.x, uv.y};
                }
            }
        }
        // A tile's own picture, where it has one and no imagery is draped
        // over it. Its coordinates are TEXCOORD_0; imagery brings its own
        // above, and a mesh has room for one set.
        int uses_image = -1;
        if (overlay == primitive.attributes.end()) {
            const int source = base_colour_image(gltf, primitive);
            const auto texcoord = primitive.attributes.find("TEXCOORD_0");
            if (source >= 0 && texcoord != primitive.attributes.end()) {
                const CesiumGltf::AccessorView<glm::vec2> uvs(gltf, texcoord->second);
                if (uvs.status() == CesiumGltf::AccessorViewStatus::Valid &&
                    uvs.size() == positions.size()) {
                    for (int64_t i = 0; i < uvs.size(); ++i) {
                        const glm::vec2 uv = uvs[i];
                        mesh.vertices[static_cast<std::size_t>(i)].uv = {uv.x, uv.y};
                    }
                    uses_image = source;
                }
            }
        }

        const auto colour = primitive.attributes.find("COLOR_0");
        if (colour == primitive.attributes.end() ||
            !read_colours(gltf, colour->second, mesh.vertices)) {
            // The shader draws the vertex colour times the texture, so a
            // textured surface starts white and the picture is what is seen.
            std::array<float, 4> base{0.8f, 0.8f, 0.8f, 1.0f};
            if (uses_image >= 0) {
                base = {1.0f, 1.0f, 1.0f, 1.0f};
            }
            if (primitive.material >= 0 &&
                static_cast<std::size_t>(primitive.material) < gltf.materials.size()) {
                const auto& pbr =
                    gltf.materials[static_cast<std::size_t>(primitive.material)]
                        .pbrMetallicRoughness;
                if (pbr) {
                    for (std::size_t k = 0; k < 4; ++k) {
                        base[k] = static_cast<float>(pbr->baseColorFactor[k]);
                    }
                }
            }
            for (Vertex& v : mesh.vertices) {
                v.colour = base;
            }
        }
        if (primitive.indices >= 0) {
            if (!read_indices(gltf, primitive.indices, mesh.indices)) {
                ++skipped;
                return;
            }
        } else {
            mesh.indices.resize(mesh.vertices.size());
            for (std::size_t i = 0; i < mesh.indices.size(); ++i) {
                mesh.indices[i] = static_cast<std::uint32_t>(i);
            }
        }
        const glm::dmat4 m = root * node;
        Placement placement;
        placement.origin = {m[3][0], m[3][1], m[3][2]};
        placement.world_from_local =
            Mat3::columns({m[0][0], m[0][1], m[0][2]}, {m[1][0], m[1][1], m[1][2]},
                          {m[2][0], m[2][1], m[2][2]});
        const auto dem = primitive.attributes.find(dem_colour_attribute);
        if (dem != primitive.attributes.end()) {
            Mesh on_dem = mesh;
            if (read_colours(gltf, dem->second, on_dem.vertices)) {
                out.dem_meshes.emplace_back(std::move(on_dem), placement);
            }
        }
        out.meshes.emplace_back(std::move(mesh), placement);
        out.mesh_image.push_back(uses_image);
    });

    // Each picture the meshes above use, decoded once. The indices recorded
    // are into the glTF's images; they become indices into `out.images`.
    std::vector<int> where(model.images.size(), -1);
    for (int& which : out.mesh_image) {
        if (which < 0) {
            continue;
        }
        const auto at = static_cast<std::size_t>(which);
        if (where[at] < 0) {
            RasterPixels pixels;
            const auto& image = model.images[at];
            if (!image.pAsset || !rgba_from_image(*image.pAsset, pixels)) {
                which = -1;
                continue;
            }
            where[at] = static_cast<int>(out.images.size());
            out.images.push_back(std::move(pixels));
        }
        which = where[at];
    }
}

// Whether a tile's imagery could not be fetched: an overlay of it settled on
// a raster tile that failed, with nothing still loading - what Cesium Native
// does when the tile's own imagery fails and no ancestor's is there to stand
// in for it.
//
// **Only once nothing of it is still loading**: a tile with any overlay still
// on its way is not failed yet, whatever another overlay of it settled on.
bool imagery_failed(const Tile& tile) {
    bool failed = false;
    for (const auto& mapped : tile.getMappedRasterTiles()) {
        if (mapped.getLoadingTile() != nullptr) {
            return false;
        }
        const auto* ready = mapped.getReadyTile();
        if (ready != nullptr &&
            ready->getState() ==
                CesiumRasterOverlays::RasterOverlayTile::LoadState::Failed) {
            failed = true;
        }
    }
    return failed;
}

// **Whether Cesium Native has wedged a tile's imagery.**
// RasterMappedTo3DTile::update (cesium-native v0.64.0, and main as of
// 2026-10-28), for a tile whose own imagery failed with nothing loaded to
// stand in, walks its ancestors for the closest one whose imagery is loaded,
// keeping whatever the last ancestor it asked gave; stopping at a loaded one,
// it uses that. Reaching the root without one, it keeps the root-most
// ancestor's answer - and if that is imagery which failed and was settled on,
// it is neither loaded (so not used) nor nothing (so the tile's own failure
// is never settled on either): the tile stays unready for ever, never
// renderable, its parent drawn in its place, and the load can count it as
// loading for ever, which an offline update waits on. It happens wherever
// the coarse levels' failures settle before the fine ones': on Linux, every
// imagery fetch refused at once, as on Windows and macOS, whose slow refusals
// made the wait never end. This is that walk, copied, for a tile whose
// imagery is failed and not settled: wedged only where it ends on an
// ancestor's failed imagery - a failure under an ancestor whose imagery
// loaded is that imagery drawn, and is not.
const CesiumRasterOverlays::RasterOverlayTile*
ready_imagery_of(const Tile& tile, const CesiumRasterOverlays::RasterOverlay& overlay) {
    for (const auto& mapped : tile.getMappedRasterTiles()) {
        const auto* ready = mapped.getReadyTile();
        if (ready != nullptr && &ready->getTileProvider().getOwner() == &overlay) {
            return mapped.getLoadingTile() != nullptr ? mapped.getLoadingTile() : ready;
        }
    }
    return nullptr;
}

bool imagery_wedged(const Tile& tile) {
    using LoadState = CesiumRasterOverlays::RasterOverlayTile::LoadState;
    for (const auto& mapped : tile.getMappedRasterTiles()) {
        const auto* loading = mapped.getLoadingTile();
        if (loading == nullptr || mapped.getReadyTile() != nullptr ||
            loading->getState() != LoadState::Failed) {
            continue;
        }
        const auto& overlay = loading->getTileProvider().getOwner();
        // An ancestor with none of the imagery - the open terrain's empty
        // tiles above its cells - changes nothing: Cesium Native's walk
        // keeps the last one found.
        const CesiumRasterOverlays::RasterOverlayTile* candidate = nullptr;
        for (const Tile* up = tile.getParent(); up != nullptr; up = up->getParent()) {
            const auto* found = ready_imagery_of(*up, overlay);
            if (found == nullptr) {
                continue;
            }
            candidate = found;
            if (candidate->getState() >= LoadState::Loaded) {
                break;
            }
        }
        if (candidate != nullptr && candidate->getState() < LoadState::Loaded) {
            return true;
        }
    }
    return false;
}

// Whether `root`'s imagery has been asked for: its overlay tile loading, or
// already settled. Its fetches go out from Cesium Native's workers, so once
// everything has stood still after this, they have been made.
bool root_imagery_asked(const Tile& root) {
    using LoadState = CesiumRasterOverlays::RasterOverlayTile::LoadState;
    for (const auto& mapped : root.getMappedRasterTiles()) {
        const auto* loading = mapped.getLoadingTile();
        if (mapped.getReadyTile() != nullptr ||
            (loading != nullptr && loading->getState() != LoadState::Placeholder &&
             loading->getState() != LoadState::Unloaded)) {
            return true;
        }
    }
    return false;
}

// **The tiles the imagery begins on**: those with content nearest the root -
// the root itself, for a provider whose root has some; for the open terrain,
// whose root and its squares are empty, every whole-degree cell made so far.
// What the imagery's test holds were built for "the root tile's" imagery is
// theirs.
void topmost_drawn(const Tile& tile, std::vector<const Tile*>& out) {
    if (!std::holds_alternative<std::string>(tile.getTileID()) ||
        !tile.getMappedRasterTiles().empty()) {
        out.push_back(&tile);
        return;
    }
    for (const Tile& child : tile.getChildren()) {
        topmost_drawn(child, out);
    }
}

std::vector<const Tile*> topmost_drawn(const Tile* root) {
    std::vector<const Tile*> out;
    if (root != nullptr) {
        topmost_drawn(*root, out);
    }
    return out;
}

// Whether every one of `tops` that has the imagery mapped has asked for it,
// and at least one has.
bool tops_imagery_asked(const std::vector<const Tile*>& tops) {
    bool any = false;
    for (const Tile* top : tops) {
        if (top->getMappedRasterTiles().empty()) {
            continue;
        }
        if (!root_imagery_asked(*top)) {
            return false;
        }
        any = true;
    }
    return any;
}

// Whether every one of `tops` with the imagery mapped to it has some of it
// settled - none loading, one ready - as the root's was taken to have when
// one of its mapped imagery tiles had; and if so, whether the first settled
// of each failed. None if not, or if none has the imagery mapped.
std::optional<bool> tops_imagery_settled(const std::vector<const Tile*>& tops) {
    bool any = false;
    bool failed = true;
    for (const Tile* top : tops) {
        if (top->getMappedRasterTiles().empty()) {
            continue;
        }
        const CesiumRasterOverlays::RasterOverlayTile* settled = nullptr;
        for (const auto& mapped : top->getMappedRasterTiles()) {
            if (mapped.getLoadingTile() == nullptr && mapped.getReadyTile() != nullptr) {
                settled = mapped.getReadyTile();
                break;
            }
        }
        if (settled == nullptr) {
            return std::nullopt;
        }
        any = true;
        failed = failed && settled->getState() ==
                               CesiumRasterOverlays::RasterOverlayTile::LoadState::Failed;
    }
    return any ? std::optional<bool>(failed) : std::nullopt;
}

// Every tile beneath `tile`, itself too, that is wedged now.
void wedged_tiles(const Tile& tile, std::unordered_set<const Tile*>& out) {
    if (imagery_wedged(tile)) {
        out.insert(&tile);
    }
    for (const Tile& child : tile.getChildren()) {
        wedged_tiles(child, out);
    }
}

// **How many of the imagery's tiles, beneath `tile` and itself, are in
// flight**: asked for and not yet answered. Cesium Native's load progress
// does not count them: a tile whose imagery is in flight with no ancestor's
// loaded to stand in is not renderable, so its parent is drawn - and the
// tile is in no load queue, its content loaded, while the imagery, a tile
// not drawn's, is not among the drawn tiles' that progress counts. Its
// progress is 100% with that tile's parent in its place. Every fetch
// refused, that is a frame coarser than without imagery, until the refusal
// lands (CI's Linux release, runs 40733120388 and 40811196271). The state
// changes only on the main thread, so a count of 0 after an update is what
// that update saw. The shot waits for it a bounded time (TerrainTiles::update,
// `longest_in_flight`).
std::size_t imagery_in_flight(const Tile& tile) {
    std::size_t n = 0;
    for (const auto& mapped : tile.getMappedRasterTiles()) {
        const auto* loading = mapped.getLoadingTile();
        if (loading != nullptr &&
            loading->getState() ==
                CesiumRasterOverlays::RasterOverlayTile::LoadState::Loading) {
            ++n;
        }
    }
    for (const Tile& child : tile.getChildren()) {
        n += imagery_in_flight(child);
    }
    return n;
}

class RendererResources final
    : public Cesium3DTilesSelection::IPrepareRendererResources {
public:
    RendererResources(Renderer& renderer, std::atomic<std::size_t>& skipped,
                      std::shared_ptr<WaitTimes> times)
        : renderer_(renderer), skipped_(skipped), times_(std::move(times)) {}

    CesiumAsync::Future<Cesium3DTilesSelection::TileLoadResultAndRenderResources>
    prepareInLoadThread(const CesiumAsync::AsyncSystem& async, TileLoadResult&& result,
                        const glm::dmat4& transform,
                        const std::any& /*rendererOptions*/) override {
        auto loaded = std::make_unique<LoadedTile>();
        if (auto* model = std::get_if<CesiumGltf::Model>(&result.contentKind)) {
            const auto began = WaitTimes::clock::now();
            std::size_t skipped = 0;
            meshes_from_model(*model, transform, *loaded, skipped);
            skipped_ += skipped;
            ++times_->meshed;
            times_->meshed_ns += WaitTimes::since_ns(began);
        }
        return async.createResolvedFuture(
            Cesium3DTilesSelection::TileLoadResultAndRenderResources{std::move(result),
                                                                     loaded.release()});
    }

    void* prepareInMainThread(Tile& tile, void* load_result) override {
        const std::unique_ptr<LoadedTile> loaded(static_cast<LoadedTile*>(load_result));
        if (!loaded) {
            return nullptr;
        }
        const auto began = WaitTimes::clock::now();
        const Uploaded uploaded(*times_, began, tile);
        auto drawn = std::make_unique<DrawnTile>();
        for (const RasterPixels& pixels : loaded->images) {
            drawn->textures.push_back(renderer_.add_texture(
                pixels.width, pixels.height, pixels.rgba.data()));
        }
        for (std::size_t i = 0; i < loaded->meshes.size(); ++i) {
            const auto& [mesh, placement] = loaded->meshes[i];
            if (mesh.indices.empty()) {
                continue;
            }
            Draw draw{renderer_.add_mesh(mesh), placement};
            const int which =
                i < loaded->mesh_image.size() ? loaded->mesh_image[i] : -1;
            if (which >= 0 && static_cast<std::size_t>(which) < drawn->textures.size()) {
                draw.texture = drawn->textures[static_cast<std::size_t>(which)];
            }
            drawn->draws.push_back(draw);
        }
        drawn->dem_meshes = std::move(loaded->dem_meshes);
        return drawn.release();
    }

    void free(Tile& /*tile*/, void* load_result, void* main_result) noexcept override {
        delete static_cast<LoadedTile*>(load_result);
        const std::unique_ptr<DrawnTile> drawn(static_cast<DrawnTile*>(main_result));
        if (drawn) {
            for (const Draw& d : drawn->draws) {
                renderer_.remove_mesh(d.mesh);
            }
            for (const Draw& d : drawn->dem_draws) {
                renderer_.remove_mesh(d.mesh);
            }
            for (const TextureId id : drawn->textures) {
                renderer_.remove_texture(id);
            }
        }
    }

    // Imagery: each tile decoded to RGBA on a worker thread, uploaded as a
    // texture on the main thread, and put on the terrain tiles it covers, with
    // the scale and offset that take a tile's coordinates into its part of it.
    void* prepareRasterInLoadThread(CesiumImage::ImageAsset& image,
                                    const std::any& /*rendererOptions*/) override {
        const auto began = WaitTimes::clock::now();
        auto pixels = std::make_unique<RasterPixels>();
        const bool made = rgba_from_image(image, *pixels);
        ++times_->pixels;
        times_->pixels_ns += WaitTimes::since_ns(began);
        if (!made) {
            ++skipped_;
            return nullptr;
        }
        return pixels.release();
    }
    void* prepareRasterInMainThread(CesiumRasterOverlays::RasterOverlayTile& /*tile*/,
                                    void* load_result) override {
        const std::unique_ptr<RasterPixels> pixels(
            static_cast<RasterPixels*>(load_result));
        if (!pixels) {
            return nullptr;
        }
        const auto began = WaitTimes::clock::now();
        auto texture = std::make_unique<RasterTexture>();
        texture->texture =
            renderer_.add_texture(pixels->width, pixels->height, pixels->rgba.data());
        ++times_->uploaded;
        times_->uploaded_ns += WaitTimes::since_ns(began);
        times_->arrived("uploaded imagery");
        return texture.release();
    }
    void freeRaster(const CesiumRasterOverlays::RasterOverlayTile& /*tile*/,
                    void* load_result, void* main_result) noexcept override {
        delete static_cast<RasterPixels*>(load_result);
        const std::unique_ptr<RasterTexture> texture(
            static_cast<RasterTexture*>(main_result));
        if (texture && texture->texture != no_texture) {
            renderer_.remove_texture(texture->texture);
        }
    }
    // Cesium Native hands over the imagery tile's own resources - what
    // prepareRasterInMainThread made - and the terrain tile, whose are the
    // draws.
    static DrawnTile* drawn_of(const Tile& tile) {
        const auto* content = tile.getContent().getRenderContent();
        return content == nullptr
                   ? nullptr
                   : static_cast<DrawnTile*>(content->getRenderResources());
    }
    void
    attachRasterInMainThread(const Tile& tile, int32_t coordinates,
                             const CesiumRasterOverlays::RasterOverlayTile& /*raster*/,
                             void* raster_result, const glm::dvec2& translation,
                             const glm::dvec2& scale) override {
        DrawnTile* drawn = drawn_of(tile);
        const auto* texture = static_cast<const RasterTexture*>(raster_result);
        if (drawn == nullptr || texture == nullptr || coordinates != 0) {
            return;
        }
        // The overlay's coordinates run north from the tile's south edge; the
        // image's rows run south from its top.
        for (Draw& d : drawn->draws) {
            d.texture = texture->texture;
            d.uv_transform = {static_cast<float>(scale.x), static_cast<float>(-scale.y),
                              static_cast<float>(translation.x),
                              static_cast<float>(1.0 - translation.y)};
        }
        drawn->imagery = true;
    }
    void
    detachRasterInMainThread(const Tile& tile, int32_t coordinates,
                             const CesiumRasterOverlays::RasterOverlayTile& /*raster*/,
                             void* /*raster_result*/) noexcept override {
        DrawnTile* drawn = drawn_of(tile);
        if (drawn == nullptr || coordinates != 0) {
            return;
        }
        for (Draw& d : drawn->draws) {
            d.texture = no_texture;
            d.uv_transform = {1.0f, 1.0f, 0.0f, 0.0f};
        }
        drawn->imagery = false;
    }

private:
    // A terrain tile's upload, timed and said when it is done, however it ends.
    struct Uploaded {
        WaitTimes& times;
        WaitTimes::clock::time_point began;
        const Tile& tile;
        Uploaded(WaitTimes& t, WaitTimes::clock::time_point b, const Tile& of)
            : times(t), began(b), tile(of) {}
        Uploaded(const Uploaded&) = delete;
        Uploaded& operator=(const Uploaded&) = delete;
        ~Uploaded() {
            ++times.uploaded;
            times.uploaded_ns += WaitTimes::since_ns(began);
            std::string named = "uploaded tile";
            if (const auto* id = std::get_if<QuadtreeTileID>(&tile.getTileID())) {
                named += " " + std::to_string(id->level) + "/" + std::to_string(id->x) +
                         "/" + std::to_string(id->y);
            }
            times.arrived(std::move(named));
        }
    };

    Renderer& renderer_;
    std::atomic<std::size_t>& skipped_;
    std::shared_ptr<WaitTimes> times_;
};

} // namespace

// Cesium ion's own asset numbers, which are the same for every account.
constexpr std::int64_t ion_world_terrain_asset = 1;      // Cesium World Terrain
constexpr std::int64_t ion_aerial_imagery_asset = 2;     // Bing Maps Aerial
constexpr std::int64_t google_photorealistic_asset = 2275207; // through ion

struct TerrainTiles::Impl {
    std::shared_ptr<std::atomic<int>> requests = std::make_shared<std::atomic<int>>(0);
    // Raised as the terrain closes: every transfer still going is given up.
    std::shared_ptr<std::atomic<bool>> closing = std::make_shared<std::atomic<bool>>(false);
    std::atomic<std::size_t> failures{0};
    std::atomic<std::size_t> skipped{0};
    // **The tileset itself refused**, and the HTTP status it was refused
    // with. Cesium Native says so through TilesetOptions::loadErrorCallback
    // and then loads nothing, ever, so a shot waiting for its tiles waits on
    // this too. Google's root through Cesium ion is refused with a 429
    // whenever ion's own Google project has spent its 150 root requests a
    // minute, which every ion user in the world shares.
    std::atomic<bool> refused{false};
    std::atomic<std::uint16_t> refused_status{0};
    bool imagery = false;
    Provider provider = Provider::open;
    // The renderer the tiles are drawn by, for a tile's DEM-coloured meshes,
    // put on the GPU when its imagery is found to have failed.
    Renderer* renderer = nullptr;
    // The open imagery's overlay, while it is draped; and whether it was given
    // up, Cesium Native having wedged it (imagery_wedged), after which
    // every tile is drawn on the DEM's colours.
    CesiumUtility::IntrusivePointer<CesiumRasterOverlays::RasterOverlay>
        imagery_overlay;
    bool imagery_given_up = false;
    // The tiles found wedged at the last look, so that one is given up for
    // only when it is found again after an update has been through it.
    std::unordered_set<const Tile*> wedged;
    // For a test, the imagery's finer fetches held until the root's has
    // failed, or with HeldImagery::late until the wait for the tiles would
    // have ended without them (CoarsestFirstAccessor); null otherwise.
    std::shared_ptr<HeldImagery> held_imagery;
    std::shared_ptr<CesiumUtility::CreditSystem> credit_system;
    // What the provider itself said must be shown, before a tile has loaded.
    std::vector<std::string> from_provider;
    // Where the time goes (WaitTimes), from the terrain's making; what the
    // DEM's files took to fetch, from TerrainOptions::dem_fetched_s; and what
    // the last shot's wait was said to have been made of (wait_said).
    // The open provider's horizon, told where the eye is at every update.
    std::shared_ptr<HorizonExcluder> horizon;
    std::shared_ptr<WaitTimes> times = std::make_shared<WaitTimes>();
    WaitTimes::clock::time_point made = WaitTimes::clock::now();
    std::function<double()> dem_fetched_s;
    std::string wait_said;
    // The figures as the last shot's wait began (WaitFigures), and when.
    WaitFigures wait_from;
    WaitTimes::clock::time_point wait_began;
    double dem_fetched_from_s = 0.0;
    std::shared_ptr<WorkerPool> workers;
    CesiumAsync::AsyncSystem async;
    std::unique_ptr<Cesium3DTilesSelection::Tileset> tileset;
    Counts counts;

    explicit Impl(int threads)
        : workers(std::make_shared<WorkerPool>(threads, times)), async(workers) {}
};

namespace {

const std::vector<Provider>& providers() {
    static const std::vector<Provider> all{Provider::open, Provider::ion,
                                           Provider::google};
    return all;
}

} // namespace

const std::vector<Provider>& every_provider() {
    return providers();
}

std::string_view name_of(Provider provider) {
    switch (provider) {
    case Provider::open:
        return "open";
    case Provider::ion:
        return "ion";
    case Provider::google:
        return "google";
    }
    return "open";
}

std::optional<Provider> provider_named(std::string_view name) {
    for (const Provider provider : providers()) {
        if (name_of(provider) == name) {
            return provider;
        }
    }
    return std::nullopt;
}

std::string provider_names() {
    std::string out;
    for (const Provider provider : providers()) {
        out += (out.empty() ? "" : ", ") + std::string(name_of(provider));
    }
    return out;
}

std::string why_not(Provider provider, const std::string& ion_token,
                    const std::string& google_key) {
    switch (provider) {
    case Provider::open:
        return {}; // the open data needs nothing of the user
    case Provider::ion:
        if (ion_token.empty()) {
            return "Cesium ion needs your own token: put it in "
                   "cesium-ion-token in glideslope's config directory, or set "
                   "GLIDESLOPE_CESIUM_ION_TOKEN. One is free from "
                   "https://cesium.com/ion/";
        }
        return {};
    case Provider::google:
        if (google_key.empty() && ion_token.empty()) {
            return "Google's Photorealistic 3D Tiles need either your own "
                   "Google Maps Platform key - google-maps-key in glideslope's "
                   "config directory, or GLIDESLOPE_GOOGLE_MAPS_KEY - or your "
                   "own Cesium ion token, which serves them too";
        }
        return {};
    }
    return {};
}

namespace {

// What Cesium ion says about an asset: where its tiles are, and the token
// that authorises them.
// Everything up to the end of a URL's host: the place a token may go to.
std::string host_of(const std::string& url) {
    const std::size_t scheme = url.find("://");
    if (scheme == std::string::npos) {
        return url;
    }
    const std::size_t slash = url.find('/', scheme + 3);
    return slash == std::string::npos ? url : url.substr(0, slash);
}

struct IonEndpoint {
    std::string type;          // "TERRAIN", "IMAGERY" or "3DTILES"
    std::string external_type; // "BING" for imagery ion does not serve itself
    std::string url;
    std::string access_token; // what ion serves itself is authorised by this
    std::string key;          // what it does not is authorised by its own
    std::string style;
    std::vector<std::string> attributions; // HTML, as ion gives it
};

// Asks Cesium ion where an asset is.
//
// **This is done here rather than by Cesium Native's own ion loader**, which
// cannot be used: in v0.64.0 `TileLoadInput::pAssetAccessor` is a reference
// member, `CesiumIonTilesetLoader` holds a `shared_ptr` to a *derived*
// accessor, and passing it makes a temporary `shared_ptr<IAssetAccessor>`
// that is bound to that reference and destroyed at the end of the statement.
// Every tile load then reads a dangling reference, which the sanitized build
// catches as a stack-use-after-scope. The open provider never meets it,
// because the types match there and no temporary is made. Asking ion for the
// endpoint is one plain GET, and the tiles are then an ordinary tileset with
// an Authorization header, which goes nowhere near that code.
IonEndpoint ion_endpoint(std::int64_t asset, const std::string& token) {
    platform::HttpRequest q;
    q.url = platform::cesium_ion_api() + "/v1/assets/" + std::to_string(asset) +
            "/endpoint?access_token=" + token;
    q.user_agent = "glideslope (+https://github.com/GavinMGlynn/glideslope)";
    // Asked on the main thread, before there is a terrain to close: a
    // program told to stop gives it up.
    q.abandon = &platform::stop_flag();
    const platform::HttpResponse response = platform::http_get(q);
    if (response.status != 200) {
        throw std::runtime_error(
            "Cesium ion would not say where asset " + std::to_string(asset) +
            " is: it answered " + std::to_string(response.status) +
            (response.status == 401 || response.status == 403
                 ? ", which means the token is not one it accepts"
                 : ""));
    }
    const world::Json said = world::parse_json(std::string_view(
        reinterpret_cast<const char*>(response.body.data()), response.body.size()));
    const world::Json* url = said.find("url");
    const world::Json* access = said.find("accessToken");
    const world::Json* type = said.find("type");
    IonEndpoint endpoint;
    if (type != nullptr && type->kind() == world::Json::Kind::string) {
        endpoint.type = type->string();
    }
    if (const world::Json* external = said.find("externalType");
        external != nullptr && external->kind() == world::Json::Kind::string) {
        endpoint.external_type = external->string();
    }
    // What ion serves itself carries a url and a token; what it does not -
    // Bing's imagery, say - carries the other service's own url and key
    // under "options" instead.
    if (url != nullptr && access != nullptr) {
        endpoint.url = url->string();
        endpoint.access_token = access->string();
    } else if (const world::Json* o = said.find("options");
               o != nullptr && o->kind() == world::Json::Kind::object) {
        if (const world::Json* u = o->find("url"); u != nullptr) {
            endpoint.url = u->string();
        }
        if (const world::Json* k = o->find("key"); k != nullptr) {
            endpoint.key = k->string();
        }
        if (const world::Json* s = o->find("mapStyle"); s != nullptr) {
            endpoint.style = s->string();
        }
    }
    if (endpoint.url.empty()) {
        throw std::runtime_error("Cesium ion's answer for asset " +
                                 std::to_string(asset) + " says nowhere to "
                                 "fetch it from");
    }
    // Quantized-mesh terrain is served from a directory whose layer.json
    // describes it; 3D Tiles are the URL itself.
    if (endpoint.type == "TERRAIN") {
        if (endpoint.url.back() != '/') {
            endpoint.url += '/';
        }
        endpoint.url += "layer.json";
    }
    // What ion says must be shown wherever the asset is drawn.
    if (const world::Json* credits = said.find("attributions");
        credits != nullptr && credits->kind() == world::Json::Kind::array) {
        for (const world::Json& credit : credits->array()) {
            if (credit.kind() != world::Json::Kind::object) {
                continue;
            }
            if (const world::Json* html = credit.find("html");
                html != nullptr && html->kind() == world::Json::Kind::string) {
                endpoint.attributions.push_back(html->string());
            }
        }
    }
    return endpoint;
}

} // namespace

TerrainTiles::TerrainTiles(Renderer& renderer, const TerrainOptions& options,
                           world::HeightSource heights)
    : impl_(std::make_unique<Impl>(options.worker_threads)) {
    register_tile_readers();
    // What is fetched, through the platform's HTTPS, kept in Cesium Native's
    // SQLite cache for as long as its caching headers allow (gfx/fetches.hpp:
    // every transfer given up once `closing` is raised, see ~TerrainTiles).
    std::shared_ptr<CesiumAsync::IAssetAccessor> accessor =
        std::make_shared<TimingAccessor>(platform_fetches(impl_->closing), impl_->times,
                                         true);
    if (!options.cache_file.empty()) {
        std::error_code error;
        std::filesystem::create_directories(options.cache_file.parent_path(), error);
        accessor = cached_fetches(accessor, open_cesium_cache(options.cache_file));
    }
    accessor = std::make_shared<TimingAccessor>(accessor, impl_->times, false);
    accessor = std::make_shared<CountingAccessor>(accessor, impl_->requests);
    impl_->dem_fetched_s = options.dem_fetched_s;
    // The two holds release on different events; one hold cannot be both.
    if (options.test_imagery_coarsest_first && options.test_imagery_late) {
        throw std::runtime_error(
            "--test-imagery-late cannot be given with --test-imagery-wedge: each "
            "holds the imagery's fetches until a different moment");
    }
    if ((options.test_imagery_coarsest_first || options.test_imagery_late) &&
        options.imagery) {
        impl_->held_imagery = std::make_shared<HeldImagery>();
        const std::string& url = options.imagery->url;
        impl_->held_imagery->prefix = url.substr(0, url.find("{TileMatrix}"));
        impl_->held_imagery->out_of_order = options.test_imagery_out_of_order;
        impl_->held_imagery->late = options.test_imagery_late;
        accessor = std::make_shared<CoarsestFirstAccessor>(accessor, impl_->held_imagery);
    }
    // Cesium ion authorises every tile, not just the tileset that names them,
    // so the token goes on each request to where that asset is served from.
    // Cesium Native does this with an accessor of its own, which cannot be
    // used here - see ion_endpoint below - so this is one of ours.
    // The query a URL carries, for its children to carry too.
    const auto query_of = [](const std::string& url) {
        const std::size_t question = url.find('?');
        return question == std::string::npos ? std::string()
                                             : url.substr(question + 1);
    };
    const auto carrying = [&accessor](const std::string& prefix,
                                      const std::string& query) {
        if (query.empty()) {
            return;
        }
        accessor = std::make_shared<QueryAccessor>(accessor, prefix, query);
    };
    const auto authorising = [&accessor](const std::string& prefix,
                                         const std::string& token) {
        // Not everything ion points at needs a token of ours. Google's
        // Photorealistic 3D Tiles come back as a URL that already carries
        // what it needs and no accessToken beside it; putting an empty
        // bearer on those requests is how they came back as errors nothing
        // could parse.
        if (token.empty()) {
            return;
        }
        accessor = std::make_shared<AuthorisingAccessor>(accessor, prefix, token);
    };
    Cesium3DTilesSelection::TilesetExternals externals{
        accessor, std::make_shared<RendererResources>(renderer, impl_->skipped, impl_->times),
        impl_->async, std::make_shared<CesiumUtility::CreditSystem>()};
    // Not whatever spdlog's default is: the log that withholds credentials.
    externals.pLogger = cesium_log();

    impl_->credit_system = externals.pCreditSystem;
    impl_->provider = options.provider;
    impl_->imagery = options.provider == Provider::open && options.imagery.has_value();
    impl_->renderer = &renderer;

    Cesium3DTilesSelection::TilesetOptions tileset_options;
    tileset_options.maximumScreenSpaceError = options.maximum_screen_space_error;
    tileset_options.ellipsoid = Ellipsoid::WGS84;
    // Fog culls what is hazy far away; the renderer draws no haze.
    tileset_options.enableFogCulling = false;
    // **Late-held imagery is not to stop the terrain loading**: past 20
    // tiles not yet renderable beneath one, Cesium Native draws that one and
    // takes its descendants out of the load queue, counted as loading for
    // as long as it does. Every tile's imagery held, that is every run, and
    // the wait would never be at 100% for the test to build its moment.
    if (impl_->held_imagery && impl_->held_imagery->late) {
        tileset_options.loadingDescendantLimit = 100000;
    }
    // Only the status is kept: Cesium Native's message names the URL, and a
    // URL to Google carries a key. Its statusCode is left at 200 when the
    // root tileset is refused (cesium-native v0.64.0,
    // TilesetContentManager.cpp), so the status is read from its message,
    // "Received status code 429 for tileset ...".
    tileset_options.loadErrorCallback =
        [impl = impl_.get()](const Cesium3DTilesSelection::TilesetLoadFailureDetails& failed) {
            std::uint16_t status = failed.statusCode;
            constexpr std::string_view said = "Received status code ";
            if (const std::size_t at = failed.message.find(said);
                at != std::string::npos) {
                unsigned long n = 0;
                for (std::size_t i = at + said.size();
                     i < failed.message.size() && failed.message[i] >= '0' &&
                     failed.message[i] <= '9' && n < 1000;
                     ++i) {
                    n = n * 10 + static_cast<unsigned long>(failed.message[i] - '0');
                }
                if (n > 0 && n < 1000) {
                    status = static_cast<std::uint16_t>(n);
                }
            }
            impl->refused_status = status;
            impl->refused = true;
        };

    if (options.provider != Provider::open) {
        const std::string reason =
            why_not(options.provider, options.ion_token, options.google_key);
        if (!reason.empty()) {
            throw std::runtime_error(reason);
        }
    }
    switch (options.provider) {
    case Provider::open: {
        // The Copernicus DEM, built into tiles here: Cesium Native streams
        // quantized-mesh and 3D Tiles, and nothing serves the DEM as either.
        impl_->horizon = std::make_shared<HorizonExcluder>();
        tileset_options.excluders.push_back(impl_->horizon);
        // **What it holds is bounded**: past this, tiles out of the view are
        // let go, least recently used first. Over the whole Earth nothing
        // else would let go of a cell flown away from.
        tileset_options.maximumCachedBytes = terrain_cached_bytes;
        // **A cell is drawn as soon as it is loaded.** Past this many tiles
        // loading beneath one, Cesium Native draws that one in their place -
        // here the empty Earth, so nothing at all was drawn until hundreds
        // of cells in view had every one arrived.
        // Over one cell alone, for the imagery's wedge tests, the cell is the
        // one drawn in their place, as it was before the terrain covered the
        // Earth, and what those tests build - the cell's imagery asked for
        // and failed while its finer fetches are held - needs it drawn: kept
        // from it, its imagery was never asked for and the hold never let go.
        if (!options.test_only_cell) {
            tileset_options.loadingDescendantLimit = 100000;
        }
        auto loader = std::make_unique<DemLoader>(std::move(heights),
                                                  options.coarse_heights, impl_->imagery,
                                                  options.test_only_cell, impl_->failures,
                                                  impl_->times);
        std::unique_ptr<Tile> root = loader->make_root();
        impl_->tileset = std::make_unique<Cesium3DTilesSelection::Tileset>(
            externals, std::move(loader), std::move(root), tileset_options);
        break;
    }
    case Provider::ion: {
        // Cesium World Terrain is ion asset 1, and Bing Maps Aerial - the
        // imagery ion drapes on it - asset 2. Both are asked for by name and
        // then fetched as ordinary tilesets; see ion_endpoint above for why.
        const IonEndpoint terrain =
            ion_endpoint(ion_world_terrain_asset, options.ion_token);
        authorising(host_of(terrain.url), terrain.access_token);
        externals.pAssetAccessor = accessor;
        impl_->tileset = std::make_unique<Cesium3DTilesSelection::Tileset>(
            externals, terrain.url, tileset_options);
        const IonEndpoint imagery =
            ion_endpoint(ion_aerial_imagery_asset, options.ion_token);
        impl_->from_provider = terrain.attributions;
        impl_->from_provider.insert(impl_->from_provider.end(),
                                    imagery.attributions.begin(),
                                    imagery.attributions.end());
        impl_->tileset->getOverlays().add(
            CesiumUtility::IntrusivePointer<CesiumRasterOverlays::RasterOverlay>(
                new CesiumRasterOverlays::BingMapsRasterOverlay(
                    "ion imagery", imagery.url, imagery.key,
                    imagery.style.empty()
                        ? CesiumRasterOverlays::BingMapsStyle::AERIAL
                        : imagery.style)));
        break;
    }
    case Provider::google: {
        // Photorealistic 3D Tiles carry their own imagery, so nothing is
        // draped on them. A Google key reaches them directly; an ion token
        // reaches the same tiles through ion's asset 2275207.
        if (!options.google_key.empty()) {
            const std::string root =
                platform::google_tiles_api() + "/v1/3dtiles/root.json?key=" +
                options.google_key;
            carrying(host_of(root), query_of(root));
            externals.pAssetAccessor = accessor;
            impl_->tileset = std::make_unique<Cesium3DTilesSelection::Tileset>(
                externals, root, tileset_options);
        } else {
            const IonEndpoint google =
                ion_endpoint(google_photorealistic_asset, options.ion_token);
            impl_->from_provider = google.attributions;
            authorising(host_of(google.url), google.access_token);
            carrying(host_of(google.url), query_of(google.url));
            externals.pAssetAccessor = accessor;
            impl_->tileset = std::make_unique<Cesium3DTilesSelection::Tileset>(
                externals, google.url, tileset_options);
        }
        break;
    }
    }

    if (impl_->imagery && options.imagery) {
        const Imagery& imagery = *options.imagery;
        CesiumRasterOverlays::WebMapTileServiceRasterOverlayOptions wmts;
        wmts.format = imagery.format;
        wmts.layer = imagery.layer;
        wmts.style = imagery.style;
        wmts.tileMatrixSetID = imagery.tile_matrix_set;
        wmts.maximumLevel = imagery.maximum_level;
        wmts.credit = imagery.credit;
        wmts.projection = CesiumGeospatial::GeographicProjection(Ellipsoid::WGS84);
        CesiumRasterOverlays::RasterOverlayOptions overlay_options;
        // **Late-held imagery is not to fill Cesium Native's loading slots**
        // (20): a tile's imagery waiting for one is queued, and counted, and
        // the wait would never be at 100% for the test to build its moment.
        if (impl_->held_imagery && impl_->held_imagery->late) {
            overlay_options.maximumSimultaneousTileLoads = 1000;
        }
        impl_->imagery_overlay =
            CesiumUtility::IntrusivePointer<CesiumRasterOverlays::RasterOverlay>(
                new CesiumRasterOverlays::WebMapTileServiceRasterOverlay(
                    "imagery", imagery.url, {}, wmts, overlay_options));
        impl_->tileset->getOverlays().add(impl_->imagery_overlay);
    }
}

void TerrainTiles::let_held_imagery_go() {
    if (!impl_->held_imagery || !impl_->held_imagery->holding()) {
        return;
    }
    HeldImagery& held = *impl_->held_imagery;
    // Everything else stood still: what this pass's loading asked for has
    // been answered, the workers have done with it, and so at the look
    // before.
    // **With late, not before the root tile's own imagery is among the
    // gathered**: gathered before it was asked for, the shallowest were
    // tiles beneath it, whose failures the root's then landed on, wedging
    // them before the late fetches went - and the shot ended on the give-up,
    // never at the moment the test builds (CI's Windows debug, run
    // 46196226994). Everything must stand still again after it is seen
    // asked for, so that its fetches have been made and gathered.
    if (held.late && tops_imagery_asked(topmost_drawn(impl_->tileset->getRootTile()))) {
        held.root_asked();
    }
    const bool still = held.stood_still(impl_->workers->idle() && *impl_->requests == 0);
    if (still) {
        if (held.late) {
            if (held.root_was_asked()) {
                held.ask_shallowest_gathered();
            }
        } else {
            held.ask_gathered();
        }
    }
    // The root's imagery settled: no loading tile left, and a ready one.
    // Settled on its failure, every tile beneath it whose imagery fails from
    // here is wedged (imagery_wedged). **Settled any other way, the held
    // fetches go too**, said so: held for ever, the shot's wait would never
    // end. The test needs imagery that fails; given imagery that loads, it
    // fails on the give-up it asks for, not on a hang.
    // **Every one of the topmost tiles' imagery settled** - for the open
    // terrain, every cell's made so far - so a wedge is built beneath each.
    if (!held.late) {
        if (const std::optional<bool> failed =
                tops_imagery_settled(topmost_drawn(impl_->tileset->getRootTile()))) {
            const std::size_t went = held.let_go();
            std::fprintf(stderr,
                         *failed ? "glideslope: the imagery's finer fetches, held for a "
                                   "test, go now: the root tile's has failed (%zu held)\n"
                                 : "glideslope: the imagery's finer fetches, held for a "
                                   "test, go now: the root tile's did not fail, so no "
                                   "wedge is built (%zu held)\n",
                         went);
            return;
        }
    }
    // **Never held for ever.** The root's own fetch may be held, behind a
    // coarser one asked for first, or wait for one of Cesium Native's
    // loading slots, which the held fill: once everything else has stood
    // still, the coarsest level held goes, and so on until the root's
    // settles; and everything goes once the first was asked for `longest`
    // ago, said so - the backstop, which the test fails on rather than
    // hanging.
    if (held.held_too_long()) {
        const std::size_t went = held.let_go();
        std::fprintf(stderr,
                     "glideslope: the imagery's finer fetches, held for a test, go now: "
                     "the root tile's had not settled %lld s after the first was asked "
                     "for, so no wedge is promised (%zu held)\n",
                     static_cast<long long>(HeldImagery::longest.count()), went);
        return;
    }
    const long level = still && !held.late ? held.let_coarsest_go() : -1;
    if (level >= 0) {
        std::fprintf(stderr,
                     "glideslope: the imagery's fetches at level %ld, held for a test, go "
                     "first: everything else stood still and the root tile's had not "
                     "settled\n",
                     level);
    }
}

void TerrainTiles::let_late_imagery_go(bool loaded, std::size_t in_flight) {
    if (!loaded || !impl_->held_imagery || !impl_->held_imagery->late ||
        !impl_->held_imagery->holding()) {
        return;
    }
    const std::size_t went = impl_->held_imagery->let_go();
    std::fprintf(stderr,
                 "glideslope: the imagery's finer fetches, held for a test, go now: the "
                 "wait for the tiles was at 100%% with %zu of the imagery's tiles in "
                 "flight (%zu held)\n",
                 in_flight, went);
}

bool TerrainTiles::give_up_wedged_imagery() {
    if (!impl_->imagery || impl_->imagery_given_up || !impl_->imagery_overlay) {
        return false;
    }
    const Tile* root = impl_->tileset->getRootTile();
    std::unordered_set<const Tile*> now;
    if (root != nullptr) {
        wedged_tiles(*root, now);
    }
    // **Wedged at two looks running**, an update between them: a tile seen
    // once may not have been through Cesium Native's own walk since its
    // imagery failed. One still wedged after it is wedged for good.
    const bool again = std::any_of(now.begin(), now.end(), [this](const Tile* t) {
        return impl_->wedged.count(t) > 0;
    });
    impl_->wedged = std::move(now);
    if (!again) {
        return false;
    }
    // **Given up whole, since a wedged tile cannot be freed alone**: taking
    // the overlay off detaches every tile's imagery, so that each is
    // renderable again, and every tile is drawn on the DEM's colours from
    // here. Its fetches had failed down to the coarsest level the imagery
    // has, which is not a host having a bad moment.
    // A test's late fetches still held: the imagery wedged before the
    // moment that test builds, which it fails on, said so.
    if (impl_->held_imagery && impl_->held_imagery->late && impl_->held_imagery->holding()) {
        std::fputs("glideslope: the late refusals were not built: the imagery wedged "
                   "before the fetches held for them went\n",
                   stderr);
    }
    impl_->tileset->getOverlays().remove(impl_->imagery_overlay);
    impl_->imagery_overlay = nullptr;
    impl_->imagery_given_up = true;
    impl_->wedged.clear();
    std::fputs("glideslope: the imagery is given up: its fetches failed, and the "
               "tiles beneath them could not settle; the terrain is drawn on the "
               "DEM's colours\n",
               stderr);
    return true;
}

namespace {

// Cesium Native's credits are HTML; the HUD draws plain text. Tags are taken
// out and the text between them kept, which is what a credit says.
std::string without_tags(const std::string& html) {
    std::string out;
    bool inside = false;
    for (const char c : html) {
        if (c == '<') {
            inside = true;
        } else if (c == '>') {
            inside = false;
        } else if (!inside) {
            out += c;
        }
    }
    // One space between words, and none either end.
    std::string tidy;
    bool space = true;
    for (const char c : out) {
        const bool blank = c == ' ' || c == '\t' || c == '\n' || c == '\r';
        if (blank) {
            space = true;
            continue;
        }
        if (space && !tidy.empty()) {
            tidy += ' ';
        }
        space = false;
        tidy += c;
    }
    return tidy;
}

} // namespace

std::vector<std::optional<double>> TerrainTiles::heights_at(
    const std::vector<world::Geodetic>& places) {
    std::vector<CesiumGeospatial::Cartographic> ask;
    ask.reserve(places.size());
    for (const world::Geodetic& g : places) {
        ask.push_back(CesiumGeospatial::Cartographic::fromDegrees(
            g.longitude_deg, g.latitude_deg, 0.0));
    }
    // **Asking once is not enough, and the answer says nothing about that.**
    // A sample reports success whether or not the tiles beneath it had
    // arrived: at Boston and Anchorage it answered, repeatably, with a
    // surface tens of kilometres below the ellipsoid, while Denver and Las
    // Vegas - whose two runway ends sit in one whole-degree cell rather than
    // straddling two, so the same call had twice as long to load - answered
    // properly. So it is asked again until two answers running agree, which
    // is the only thing that says the tiles it needed were there.
    constexpr int asks = 8;
    constexpr double settled_m = 0.01;
    std::vector<std::optional<double>> out(places.size(), std::nullopt);
    std::vector<std::optional<double>> before;
    for (int ask_round = 0; ask_round < asks; ++ask_round) {
        auto asked = impl_->tileset->sampleHeightMostDetailed(ask);
        // The answer needs tiles, which need the workers, whose results are
        // taken up here: waiting on the future alone would wait for ever.
        constexpr int rounds = 1200; // at 50 ms, a minute at most
        for (int round = 0;
             round < rounds && !asked.isReady() && !platform::stop_requested(); ++round) {
            impl_->tileset->loadTiles();
            impl_->async.dispatchMainThreadTasks();
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        if (platform::stop_requested()) {
            return out; // told to stop: what is known, and no more waiting
        }
        if (!asked.isReady()) {
            continue; // not this time; the loading above carries on regardless
        }
        const Cesium3DTilesSelection::SampleHeightResult result =
            asked.waitInMainThread();
        out.assign(places.size(), std::nullopt);
        for (std::size_t i = 0; i < out.size() && i < result.positions.size(); ++i) {
            if (i < result.sampleSuccess.size() && result.sampleSuccess[i]) {
                out[i] = result.positions[i].height;
            }
        }
        // **A place that has not answered is not a place that has settled.**
        // Comparing "no answer" with "no answer" and calling them equal
        // would stop the asking on the second round, which is the least
        // loading time this can give - and a cell whose terrain is merely
        // slow would be reported as having no surface. So every place must
        // have a height, and two rounds running must agree on it.
        bool all_answered = true;
        for (const std::optional<double>& height : out) {
            if (!height) {
                all_answered = false;
                break;
            }
        }
        if (all_answered && !before.empty()) {
            bool same = true;
            for (std::size_t i = 0; i < out.size(); ++i) {
                if (!before[i] || std::abs(*out[i] - *before[i]) > settled_m) {
                    same = false;
                    break;
                }
            }
            if (same) {
                return out;
            }
        }
        before = out;
    }
    return out;
}

Provider TerrainTiles::provider() const {
    return impl_->provider;
}

std::vector<std::string> TerrainTiles::credits() const {
    std::vector<std::string> out;
    for (const std::string& html : impl_->from_provider) {
        std::string text = without_tags(html);
        if (!text.empty() && std::find(out.begin(), out.end(), text) == out.end()) {
            out.push_back(std::move(text));
        }
    }
    if (impl_->credit_system) {
        const CesiumUtility::CreditsSnapshot& snapshot =
            impl_->credit_system->getSnapshot();
        for (const CesiumUtility::Credit& credit : snapshot.currentCredits) {
            std::string text = without_tags(impl_->credit_system->getHtml(credit));
            if (!text.empty() &&
                std::find(out.begin(), out.end(), text) == out.end()) {
                out.push_back(std::move(text));
            }
        }
    }
    return out;
}

Imagery open_imagery() {
    Imagery imagery;
    imagery.url =
        "https://tiles.maps.eox.at/wmts/1.0.0/{Layer}/{Style}/{TileMatrixSet}/"
        "{TileMatrix}/{TileRow}/{TileCol}.jpg";
    imagery.layer = "s2cloudless";
    imagery.style = "default";
    imagery.tile_matrix_set = "WGS84";
    imagery.format = "image/jpeg";
    // Level 13 is 9.5 m a pixel at the equator, as fine as the 10 m mosaic.
    imagery.maximum_level = 13;
    imagery.credit = "Sentinel-2 cloudless - https://s2maps.eu by EOX IT Services GmbH "
                     "(Contains modified Copernicus Sentinel data 2016)";
    return imagery;
}

TerrainTiles::~TerrainTiles() {
    // **Every transfer still going is given up first.** What follows waits
    // for the tileset's loads and for every request in flight, and a tile
    // server that answers and then never finishes - a body a byte at a time
    // defeats every stall timeout there is - kept that wait going for ever:
    // the program never ended, and held its cache open while it did not
    // (a tail, and tests/cmake/ion_stalled.cmake). Nothing is waiting for
    // what they would bring, so each ends at once as a failed request.
    impl_->closing->store(true);
    // Imagery held for a test goes now, to fail at once with the rest.
    if (impl_->held_imagery) {
        impl_->held_imagery->let_go();
    }
    // Cesium Native finishes destroying a tileset on the main thread, freeing
    // each tile's meshes as it goes.
    auto destroyed = impl_->tileset->getAsyncDestructionCompleteEvent();
    impl_->tileset.reset();
    while (!destroyed.isReady()) {
        impl_->async.dispatchMainThreadTasks();
        std::this_thread::yield();
    }
    // And its workers stop here, with it, whatever still holds them - once no
    // request is in flight, what they were doing is done, and what that left
    // for the main thread has run, which may have given them more. Work left
    // waiting when they stop would never run, and what it holds - Cesium
    // Native's imagery among it - never be freed.
    for (;;) {
        const bool idle = impl_->workers->idle() && *impl_->requests == 0;
        bool dispatched = false;
        while (impl_->async.dispatchOneMainThreadTask()) {
            dispatched = true;
        }
        if (idle && !dispatched) {
            break;
        }
        std::this_thread::yield();
    }
    impl_->workers->stop();
}

namespace {

// Where a ray from `eye` along `direction` first meets the WGS84 ellipsoid, or
// none if it misses: scaled by the semi-axes, a unit sphere's nearer root.
std::optional<world::Geodetic> where_ellipsoid_met(const world::Ecef& eye,
                                                   const glm::dvec3& direction) {
    const glm::dvec3 radii = Ellipsoid::WGS84.getRadii();
    const glm::dvec3 o(eye.x / radii.x, eye.y / radii.y, eye.z / radii.z);
    const glm::dvec3 d = direction / radii;
    const double a = glm::dot(d, d);
    const double b = 2.0 * glm::dot(o, d);
    const double c = glm::dot(o, o) - 1.0;
    const double disc = b * b - 4.0 * a * c;
    if (a <= 0.0 || disc < 0.0) {
        return std::nullopt;
    }
    const double t = (-b - std::sqrt(disc)) / (2.0 * a);
    if (t < 0.0) {
        return std::nullopt;
    }
    return world::to_geodetic({eye.x + direction.x * t, eye.y + direction.y * t,
                               eye.z + direction.z * t});
}

} // namespace

std::vector<Draw> TerrainTiles::update(const Camera& camera, int width, int height,
                                       bool complete) {
    const Mat3& axes = camera.world_from_camera;
    const glm::dvec3 up(axes.m[3], axes.m[4], axes.m[5]);
    const glm::dvec3 direction(-axes.m[6], -axes.m[7], -axes.m[8]);
    const double aspect = static_cast<double>(width) / static_cast<double>(height);
    const double vertical = camera.vertical_fov_rad;
    const double horizontal = 2.0 * std::atan(std::tan(vertical / 2.0) * aspect);
    const Cesium3DTilesSelection::ViewState view(
        glm::dvec3(camera.position.x, camera.position.y, camera.position.z), direction,
        up, glm::dvec2(width, height), horizontal, vertical, Ellipsoid::WGS84);

    auto& tileset = *impl_->tileset;
    auto& group = tileset.getDefaultViewGroup();
    const world::Ecef eye{camera.position.x, camera.position.y, camera.position.z};
    if (impl_->horizon) {
        impl_->horizon->look_from(eye);
    }
    // The passes a shot's wait took, and where it began.
    long long passes = 0;
    if (complete) {
        begin_the_wait();
    }

    // **"Every tile this view needs" is a finite thing only for the open
    // provider.** Its terrain is built here, over a region, and stops at the
    // DEM's own spacing, so waiting for all of it makes the same command draw
    // the same terrain on every machine - which is what a shot is for.
    //
    // A streamed provider has no such end: it covers the Earth and refines
    // until it runs out of levels, and what arrives depends on the network
    // and on the provider. Waiting for all of it ran past 25 minutes. So it
    // is given a settling instead - rounds of loading until what is drawn
    // stops growing, and never more than the cap - and its frame is not
    // claimed to be the same everywhere, because it cannot be. What is
    // claimed of it is that it drew terrain, and that its attribution is on
    // it.
    const bool finite = impl_->provider == Provider::open;
    if (complete && !finite) {
        // Refinement arrives in waves - a level loads, and asking again
        // asks for the one below it - so "settled" has to mean quiet for a
        // while, not quiet for a moment: at half a second it stopped at
        // level 2 where waiting for everything reaches level 12.
        constexpr int rounds = 900;    // at 50 ms, three quarters of a minute
        constexpr int steady_for = 60; // three seconds unchanged
        std::size_t was = 0;
        std::size_t was_deepest = 0;
        std::size_t was_held = 0;
        int steady = 0;
        // A program told to stop does not wait for its terrain to settle.
        for (int round = 0; round < rounds && !platform::stop_requested() && !impl_->refused;
             ++round) {
            ++passes;
            const auto& loading = tileset.updateViewGroup(group, {view}, 0.0f);
            tileset.loadTiles();
            // What the workers finished has to be taken up here: the offline
            // wait does this itself, and without it nothing ever arrives.
            impl_->async.dispatchMainThreadTasks();
            std::size_t drawn = 0;
            std::size_t deepest = 0;
            for (const auto& tile : loading.tilesToRenderThisFrame) {
                if (tile->getContent().getRenderContent() == nullptr) {
                    continue;
                }
                ++drawn;
                if (const auto* id = std::get_if<QuadtreeTileID>(&tile->getTileID())) {
                    deepest = std::max<std::size_t>(deepest, id->level);
                }
            }
            // How many tiles the tileset holds, which keeps rising while it
            // is still refining. What is drawn can sit still for a moment
            // part-way down, and the level cannot be watched at all for a
            // tileset whose tiles are not a quadtree - Google's are not, and
            // reported level 0 throughout while it was still coming.
            const auto held =
                static_cast<std::size_t>(tileset.getNumberOfTilesLoaded());
            steady = drawn == was && deepest == was_deepest && held == was_held
                         ? steady + 1
                         : 0;
            was = drawn;
            was_deepest = deepest;
            was_held = held;
            if (drawn > 0 && steady >= steady_for) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }
    // **A shot of a streamed tileset that failed is not drawn.** Nothing will
    // ever arrive, and a frame of empty sky said nothing of why.
    //
    // **Only a refusal for now is the provider's to answer for**: a 429, its
    // quota spent, and a 503, unavailable - the two Google's Map Tiles API
    // error handling page says to try again later. Their text, "could not
    // download the ... terrain's tileset: the provider answered 429", is what
    // a test reads to report itself skipped. Any other failure - a 401 or 403
    // for a key it does not take, a 404, a root it could not read, or a
    // message whose status could not be read from it - is ours to fix, and
    // is said in words no test skips on.
    if (complete && !finite && impl_->refused) {
        const std::uint16_t status = impl_->refused_status;
        const std::string name(name_of(impl_->provider));
        if (status == 429 || status == 503) {
            throw std::runtime_error(
                "could not download the " + name +
                " terrain's tileset: the provider answered " + std::to_string(status) +
                (status == 429 ? ", its quota of requests spent for now"
                               : ", unavailable for now"));
        }
        throw std::runtime_error(
            "the " + name + " terrain's tileset failed to load: " +
            (status == 0 || status == 200
                 ? std::string("no status was given for it")
                 : "the provider answered " + std::to_string(status)));
    }
    // **The open provider's wait for every tile, done here** rather than by
    // Tileset::updateViewGroupOffline, whose loop it is - and which waited for
    // ever on imagery Cesium Native had wedged (imagery_wedged), the
    // shot never drawn: on CI's Windows and macOS, every imagery fetch
    // refused, the test timed out at 900 s (run 40627612271). Wedged imagery
    // is given up as it is found, and the wait ends as Cesium Native's does.
    // **Copied from cesium-native v0.64.0** (Tileset.cpp,
    // Tileset::updateViewGroupOffline, less its fading): on an upgrade, hold
    // it to theirs again, and see whether RasterMappedTo3DTile::update still
    // wedges (imagery_wedged) - this test pins it:
    // a_window_client_whose_imagery_cannot_be_fetched_still_draws_its_frame_on_the_dems_colours_and_says_why.
    //
    // **It ends only on a pass that gave nothing up**: taking the imagery off
    // changes what is drawn, so a pass that reached 100% and gave it up is
    // followed by another, or the frame is the one from before - wedged
    // tiles' parents in their place (19 tiles to level 6 here, against 26 to
    // level 7, seen with the give-up made to land on the last pass).
    const Cesium3DTilesSelection::ViewUpdateResult* result = nullptr;
    if (complete && finite) {
        impl_->async.dispatchMainThreadTasks();
        result = &tileset.updateViewGroup(group, {view}, 0.0f);
        // When the wait was first at 100% but for imagery in flight: an
        // answer that never finishes - a body a byte at a time - is waited
        // for `longest_in_flight` and no longer, said so, and the shot drawn
        // as it is. A bound on a hang, not on a slow machine.
        constexpr std::chrono::seconds longest_in_flight{120};
        std::optional<std::chrono::steady_clock::time_point> waiting_since;
        for (;;) {
            ++passes;
            let_held_imagery_go();
            // Nor on one with a tile seen wedged and not yet seen again, nor
            // while a test's imagery is held.
            const bool gave_up = give_up_wedged_imagery();
            // Late-held imagery (HeldImagery::late) is in flight to the wait, as
            // a slow refusal is: it does not hold the wait up itself.
            const bool holding = impl_->held_imagery && !impl_->held_imagery->late &&
                                 impl_->held_imagery->holding();
            // **Nor while any of the imagery is in flight**
            // (imagery_in_flight): Cesium Native's 100% does not count it,
            // and its tiles' parents are drawn in their place until it is
            // answered.
            const bool loaded = !gave_up && !holding && impl_->wedged.empty() &&
                                group.getPreviousLoadProgressPercentage() >= 100.0f;
            const Tile* root = tileset.getRootTile();
            const std::size_t in_flight = root != nullptr ? imagery_in_flight(*root) : 0;
            if ((loaded && in_flight == 0) || platform::stop_requested()) {
                break;
            }
            if (!loaded) {
                waiting_since.reset();
            } else if (!waiting_since) {
                waiting_since = std::chrono::steady_clock::now();
            } else if (std::chrono::steady_clock::now() - *waiting_since >=
                       longest_in_flight) {
                std::fprintf(stderr,
                             "glideslope: %zu of the imagery's tiles were still in flight "
                             "%lld s after every other tile had loaded; the shot is drawn "
                             "without waiting for them\n",
                             in_flight, static_cast<long long>(longest_in_flight.count()));
                break;
            }
            let_late_imagery_go(loaded, in_flight);
            tileset.getExternals().pAssetAccessor->tick();
            impl_->async.dispatchMainThreadTasks();
            tileset.loadTiles();
            impl_->async.dispatchMainThreadTasks();
            result = &tileset.updateViewGroup(group, {view}, 0.0f);
        }
    } else {
        let_held_imagery_go();
        give_up_wedged_imagery();
        // **What the workers finished is taken up every frame**, as the wait
        // above takes it up every pass: without it a frame's loads were
        // asked for and never arrived, and outside a shot's wait no tile
        // was ever drawn - an eye flown along a route had nothing beneath it.
        tileset.getExternals().pAssetAccessor->tick();
        impl_->async.dispatchMainThreadTasks();
        result = &tileset.updateViewGroup(group, {view}, 0.0f);
        tileset.loadTiles();
    }

    std::vector<Draw> draws;
    impl_->counts.drawn = 0;
    impl_->counts.deepest = 0;
    impl_->counts.at_centre.reset();
    const std::optional<world::Geodetic> centre = where_ellipsoid_met(eye, direction);
    impl_->counts.without_imagery = 0;
    impl_->counts.imagery_failed = 0;
    for (const auto& tile : result->tilesToRenderThisFrame) {
        const auto* content = tile->getContent().getRenderContent();
        if (content == nullptr) {
            continue;
        }
        auto* drawn = static_cast<DrawnTile*>(content->getRenderResources());
        if (drawn == nullptr) {
            continue;
        }
        ++impl_->counts.drawn;
        // **A tile whose imagery could not be fetched is drawn on the DEM's
        // colours**, and counted apart: Cesium Native marks its imagery
        // failed when no ancestor's could stand in for it either, and
        // attaches nothing. Any other tile without its imagery is drawn as
        // it is, on the light alone, and counted as without it.
        if (impl_->imagery && !drawn->imagery &&
            (impl_->imagery_given_up || imagery_failed(*tile)) &&
            (!drawn->dem_meshes.empty() || !drawn->dem_draws.empty())) {
            if (drawn->dem_draws.empty()) {
                for (const auto& [mesh, placement] : drawn->dem_meshes) {
                    if (!mesh.indices.empty()) {
                        drawn->dem_draws.push_back(
                            Draw{impl_->renderer->add_mesh(mesh), placement});
                    }
                }
                drawn->dem_meshes.clear();
            }
            draws.insert(draws.end(), drawn->dem_draws.begin(), drawn->dem_draws.end());
            ++impl_->counts.imagery_failed;
        } else {
            draws.insert(draws.end(), drawn->draws.begin(), drawn->draws.end());
            if (impl_->imagery && !drawn->imagery) {
                ++impl_->counts.without_imagery;
            }
        }
        if (const auto* id = std::get_if<QuadtreeTileID>(&tile->getTileID())) {
            impl_->counts.deepest =
                std::max<std::size_t>(impl_->counts.deepest, id->level);
            if (impl_->provider == Provider::open && centre) {
                const world::GeoRectangle r = DemLoader::rectangle(*id);
                if (centre->latitude_deg >= r.south_deg && centre->latitude_deg < r.north_deg &&
                    centre->longitude_deg >= r.west_deg && centre->longitude_deg < r.east_deg) {
                    impl_->counts.at_centre = id->level;
                }
            }
        }
    }
    impl_->counts.loaded = static_cast<std::size_t>(tileset.getNumberOfTilesLoaded());
    impl_->counts.load_progress = group.getPreviousLoadProgressPercentage();
    impl_->counts.bytes = static_cast<std::size_t>(std::max<int64_t>(0, tileset.getTotalDataBytes()));
    impl_->counts.failed = impl_->failures.load();
    impl_->counts.skipped = impl_->skipped.load();
    if (complete) {
        say_the_wait(passes);
    }
    return draws;
}

namespace {

double seconds(long long ns) {
    return static_cast<double>(ns) / 1e9;
}

} // namespace

void TerrainTiles::begin_the_wait() {
    impl_->wait_from = WaitFigures::of(*impl_->times);
    impl_->wait_began = WaitTimes::clock::now();
    impl_->dem_fetched_from_s = impl_->dem_fetched_s ? impl_->dem_fetched_s() : 0.0;
    impl_->times->longest_network_ns = 0;
}

void TerrainTiles::say_the_wait(long long passes) {
    WaitTimes& t = *impl_->times;
    const auto ended = WaitTimes::clock::now();
    const WaitFigures d = WaitFigures::of(t).since(impl_->wait_from);
    const auto ns_between = [](WaitTimes::clock::time_point a, WaitTimes::clock::time_point b) {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(b - a).count();
    };
    const double dem_fetched_s =
        (impl_->dem_fetched_s ? impl_->dem_fetched_s() : 0.0) - impl_->dem_fetched_from_s;
    char line[1024];
    std::snprintf(
        line, sizeof line,
        "glideslope: the shot's wait for its terrain took %.1f s in %lld passes, "
        "%.1f s after the terrain was made: %lld fetches answered in %.1f s summed, "
        "%lld of them by the network in %.1f s summed (the longest %.1f s), the DEM's "
        "files fetched in %.1f s; %lld tiles built from the DEM in %.1f s, waiting %.1f s "
        "summed for their turns; %lld tiles meshed in %.1f s; %lld imagery tiles to "
        "RGBA in %.1f s; workers busy %.1f s summed; %lld uploads in %.1f s on the main "
        "thread",
        seconds(ns_between(impl_->wait_began, ended)), passes,
        seconds(ns_between(impl_->made, impl_->wait_began)), d.asked, seconds(d.asked_ns),
        d.network, seconds(d.network_ns), seconds(t.longest_network_ns.load()),
        dem_fetched_s, d.built, seconds(d.built_ns), seconds(d.built_queued_ns), d.meshed,
        seconds(d.meshed_ns), d.pixels, seconds(d.pixels_ns), seconds(d.workers_ns),
        d.uploaded, seconds(d.uploaded_ns));
    std::string said = line;
    {
        const std::lock_guard lock(t.mutex);
        bool first = true;
        for (auto it = t.last.rbegin(); it != t.last.rend(); ++it) {
            if (it->first < impl_->wait_began) {
                break;
            }
            char when[64];
            std::snprintf(when, sizeof when, " %.1f s before its end",
                          seconds(ns_between(it->first, ended)));
            said += (first ? "; the last to arrive: " : ", ") + it->second + when;
            first = false;
        }
        if (first) {
            said += "; nothing arrived during it";
        }
    }
    impl_->wait_said = said;
}

std::string TerrainTiles::wait_said() const {
    return impl_->wait_said;
}

TerrainTiles::Counts TerrainTiles::counts() const {
    return impl_->counts;
}

} // namespace glideslope::gfx
