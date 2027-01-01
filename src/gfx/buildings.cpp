#include "gfx/buildings.hpp"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <exception>
#include <map>
#include <mutex>
#include <numbers>
#include <thread>
#include <utility>

namespace glideslope::gfx {

namespace {


using Key = BuildingTile;

std::size_t bytes_of(const Mesh& mesh) {
    return mesh.vertices.size() * sizeof(mesh.vertices[0]) +
           mesh.indices.size() * sizeof(mesh.indices[0]) +
           mesh.normals.size() * sizeof(mesh.normals[0]);
}

} // namespace

struct BuildingTiles::Impl {
    Renderer& renderer;
    BuildingSource source;
    GroundAt ground;

    enum class State { queued, working, made, drawn, empty, failed };
    struct Tile {
        State state = State::queued;
        std::optional<BuildingMesh> made; // made, not yet on the GPU
        std::optional<BuildingMesh> made_far; // its buildings seen from afar, if any
        MeshId mesh = 0;
        std::optional<MeshId> far; // drawn past buildings_near_m; none draws nothing there
        Placement placement;
        std::size_t buildings = 0;
        std::size_t far_buildings = 0;
        std::size_t forced = 0;
        std::size_t bytes = 0; // its meshes', on the GPU
        std::chrono::steady_clock::time_point failed_at{};
    };

    mutable std::mutex mutex;
    std::condition_variable asked;   // a tile queued, or the end
    std::condition_variable settled; // a tile made, empty or failed
    std::map<Key, Tile> tiles;
    std::deque<Key> queue;
    bool ending = false;
    std::size_t failed_ever = 0;
    std::size_t failed_downloading = 0;
    std::size_t let_go = 0;       // tiles taken off the GPU, ever
    std::size_t let_go_bytes = 0; // and their meshes' bytes
    std::optional<double> ground_seen_m; // the ground under the last tile made
    std::string last_failure;
    Counts last;
    std::vector<std::thread> workers;

    Impl(Renderer& r, BuildingSource s, GroundAt g)
        : renderer(r), source(std::move(s)), ground(std::move(g)) {}

    void work() {
        std::unique_lock lock(mutex);
        while (true) {
            asked.wait(lock, [&] { return ending || !queue.empty(); });
            if (ending) {
                return;
            }
            const Key key = queue.front();
            queue.pop_front();
            tiles[key].state = State::working;
            lock.unlock();
            std::optional<BuildingMesh> made;
            std::optional<BuildingMesh> made_far;
            std::string failure;
            bool empty = false;
            try {
                const std::optional<world::TileFootprints> footprints =
                    source(key.first, key.second);
                if (!footprints || footprints->footprints.empty()) {
                    empty = true;
                } else {
                    const auto [lat, lon] = world::tile_place(
                        world::buildings_zoom, key.first + 0.5, key.second + 0.5);
                    made = building_mesh(*footprints, ground, {lat, lon, ground(lat, lon)});
                    // **Footprints that made nothing are no buildings**: every
                    // one of them too small, or cut to a sliver by the tile's
                    // edge - and the renderer takes no empty mesh. Seen
                    // flying from Sydney to Melbourne.
                    if (made->mesh.indices.empty()) {
                        made.reset();
                        empty = true;
                    } else {
                        world::TileFootprints afar;
                        for (const world::Footprint& f : footprints->footprints) {
                            if (seen_from_afar(f)) {
                                afar.footprints.push_back(f);
                            }
                        }
                        BuildingMesh far =
                            building_mesh(afar, ground, {lat, lon, ground(lat, lon)});
                        if (!far.mesh.indices.empty()) {
                            made_far = std::move(far);
                        }
                    }
                }
            } catch (const std::exception& e) {
                failure = e.what();
            }
            lock.lock();
            Tile& tile = tiles[key];
            if (!failure.empty()) {
                tile.state = State::failed;
                tile.failed_at = std::chrono::steady_clock::now();
                ++failed_ever;
                if (failure.find("could not download") != std::string::npos) {
                    ++failed_downloading;
                }
                last_failure = failure;
            } else if (empty) {
                tile.state = State::empty;
            } else {
                tile.state = State::made;
                tile.made = std::move(made);
                tile.made_far = std::move(made_far);
            }
            settled.notify_all();
        }
    }
};

BuildingTiles::BuildingTiles(Renderer& renderer, BuildingSource source, GroundAt ground,
                             int workers)
    : impl_(std::make_unique<Impl>(renderer, std::move(source), std::move(ground))) {
    for (int i = 0; i < std::max(1, workers); ++i) {
        impl_->workers.emplace_back([this] { impl_->work(); });
    }
}

BuildingTiles::~BuildingTiles() {
    {
        const std::lock_guard lock(impl_->mutex);
        impl_->ending = true;
    }
    impl_->asked.notify_all();
    for (std::thread& t : impl_->workers) {
        t.join();
    }
    for (auto& [key, tile] : impl_->tiles) {
        if (tile.state == Impl::State::drawn) {
            impl_->renderer.remove_mesh(tile.mesh);
            if (tile.far) {
                impl_->renderer.remove_mesh(*tile.far);
            }
        }
    }
}

std::vector<Draw> BuildingTiles::update(const Camera& camera, const world::Ecef& sun,
                                        bool complete, const std::function<bool()>& stop) {
    using State = Impl::State;
    Impl& m = *impl_;
    const world::Geodetic eye = world::to_geodetic(camera.position);
    // **The eye's height above the ground, as the tiles made say it**: the
    // ground under the last one put on the GPU. From 10 km up over a city
    // none is within range, and none is had. Before any is made the ground
    // is not known, and the eye is taken to be on it: a city 4 km up - El
    // Alto - would otherwise never have its first.
    std::optional<double> ground;
    {
        const std::lock_guard lock(m.mutex);
        ground = m.ground_seen_m;
    }
    const double above = ground ? std::max(0.0, eye.height_m - *ground) : 0.0;
    // Every tile within range, nearest first.
    const std::vector<std::pair<double, Key>> wanted =
        building_tiles_in_range(eye, ground, buildings_range_m);

    std::unique_lock lock(m.mutex);
    const auto now = std::chrono::steady_clock::now();
    // The queue asked again, nearest first, of what is wanted now.
    m.queue.clear();
    for (const auto& [d, key] : wanted) {
        auto found = m.tiles.find(key);
        if (found == m.tiles.end()) {
            m.tiles[key].state = State::queued;
            m.queue.push_back(key);
        } else if (found->second.state == State::queued) {
            m.queue.push_back(key);
        } else if (found->second.state == State::failed &&
                   now - found->second.failed_at >= buildings_retry) {
            found->second.state = State::queued;
            m.queue.push_back(key);
        }
    }
    // Queued and no longer wanted: forgotten.
    for (auto it = m.tiles.begin(); it != m.tiles.end();) {
        if (it->second.state == State::queued &&
            std::find(m.queue.begin(), m.queue.end(), it->first) == m.queue.end()) {
            it = m.tiles.erase(it);
        } else {
            ++it;
        }
    }
    m.asked.notify_all();

    const auto pending = [&] {
        std::size_t n = 0;
        for (const auto& [d, key] : wanted) {
            const State s = m.tiles[key].state;
            if (s == State::queued || s == State::working) {
                ++n;
            }
        }
        return n;
    };
    if (complete) {
        while (pending() > 0 && !(stop && stop())) {
            m.settled.wait_for(lock, std::chrono::milliseconds(50));
        }
    }

    // Made tiles onto the GPU; tiles too far let go.
    Counts counts;
    std::vector<Draw> draws;
    for (auto it = m.tiles.begin(); it != m.tiles.end();) {
        Impl::Tile& tile = it->second;
        const double d = std::hypot(distance_to_building_tile(eye, it->first), above);
        if (d > buildings_kept_m &&
            (tile.state == State::drawn || tile.state == State::made ||
             tile.state == State::empty || tile.state == State::failed)) {
            if (tile.state == State::drawn) {
                m.renderer.remove_mesh(tile.mesh);
                if (tile.far) {
                    m.renderer.remove_mesh(*tile.far);
                }
                ++m.let_go;
                m.let_go_bytes += tile.bytes;
            }
            it = m.tiles.erase(it);
            continue;
        }
        if (tile.state == State::made) {
            tile.mesh = m.renderer.add_mesh(tile.made->mesh);
            tile.bytes = bytes_of(tile.made->mesh);
            m.ground_seen_m = world::to_geodetic(tile.made->placement.origin).height_m;
            tile.placement = tile.made->placement;
            tile.buildings = tile.made->buildings;
            tile.forced = tile.made->forced;
            if (tile.made_far) {
                tile.far = m.renderer.add_mesh(tile.made_far->mesh);
                tile.bytes += bytes_of(tile.made_far->mesh);
                tile.far_buildings = tile.made_far->buildings;
            }
            tile.made.reset();
            tile.made_far.reset();
            tile.state = State::drawn;
        }
        if (tile.state == State::drawn) {
            ++counts.held;
            counts.held_bytes += tile.bytes;
        }
        if (tile.state == State::drawn && d <= buildings_range_m) {
            const bool near = d <= buildings_near_m;
            if (near || tile.far) {
                Draw draw;
                draw.mesh = near ? tile.mesh : *tile.far;
                draw.placement = tile.placement;
                draw.sun = sun;
                draws.push_back(draw);
                ++counts.drawn;
                counts.buildings += near ? tile.buildings : tile.far_buildings;
            }
            counts.forced += tile.forced;
        }
        if (tile.state == State::empty && d <= buildings_range_m) {
            ++counts.empty;
        }
        ++it;
    }
    counts.pending = pending();
    counts.failed = m.failed_ever;
    counts.failed_downloading = m.failed_downloading;
    counts.let_go = m.let_go;
    counts.let_go_bytes = m.let_go_bytes;
    m.last = counts;
    return draws;
}

BuildingTiles::Counts BuildingTiles::counts() const {
    const std::lock_guard lock(impl_->mutex);
    return impl_->last;
}

std::string BuildingTiles::last_failure() const {
    const std::lock_guard lock(impl_->mutex);
    return impl_->last_failure;
}

} // namespace glideslope::gfx
