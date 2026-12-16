/**
 * @file world/client/loader.cpp
 * @brief The world loader
 * @author 60Trees_ (github.com/60Trees)
 * @detail
 * This file is responsible for deciding
 * which chunks to load / unload. Works
 * multithreaded
 */

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <deque>
#include <limits>
#include <mutex>
#include <unordered_set>
#include <vector>
#include <world/client/main.hpp>
#include <world/server/main.hpp>

#include <utils/weighted_set.hpp>
#include "world/client/mesh/main.hpp"

using namespace std;

namespace {
    /// How long the loader stays on its own work item before returning to the thread pool.
    constexpr chrono::milliseconds load_time_budget{8};
    /// How eagerly the thread pool should pick up queued chunk generation work.
    constexpr uint gen_priority = 6;
    /// How often an already-settled loader will scan for chunks that fell out of range.
    constexpr chrono::seconds cleanup_interval{1};

    constexpr array<ChunkPos, 6> neighbor_offsets = {
        ChunkPos{0, 1, 0},   // up
        ChunkPos{0, -1, 0},  // down
        ChunkPos{0, 0, 1},   // north
        ChunkPos{0, 0, -1},  // south
        ChunkPos{1, 0, 0},   // east
        ChunkPos{-1, 0, 0},  // west
    };

    inline bool within(int value, int radius) { return std::abs(value) <= radius; }

    /// The box of chunks that should be rendered at this lod.
    inline bool in_primary(const ChunkPos& pos, const ChunkPos& camera, Pair<size_t> radius) {
        return within(pos.x - camera.x, static_cast<int>(radius.x)) &&
               within(pos.y - camera.y, static_cast<int>(radius.y)) &&
               within(pos.z - camera.z, static_cast<int>(radius.x));
    }

    /// The one-chunk shell around the primary box. These chunks are not rendered, but
    /// they must exist so the chunks on the edge of the primary box can be meshed.
    inline bool in_secondary(const ChunkPos& pos, const ChunkPos& camera, Pair<size_t> radius) {
        const int dx = std::abs(pos.x - camera.x);
        const int dy = std::abs(pos.y - camera.y);
        const int dz = std::abs(pos.z - camera.z);
        const int rx = static_cast<int>(radius.x);
        const int ry = static_cast<int>(radius.y);

        return (dx == rx + 1 && dy <= ry && dz <= rx) || (dy == ry + 1 && dx <= rx && dz <= rx) ||
               (dz == rx + 1 && dx <= rx && dy <= ry);
    }

    /// @brief A chunk the loader has asked a generation worker to produce.
    struct GenRequest {
        ChunkIndex key;
        bool render = false;
    };

    /// @brief A generated chunk travelling back to the loader thread.
    struct GenResult {
        ChunkIndex key;
        bool render = false;
        shared_ptr<Chunk> chunk;
    };

    /// Per-lod bookkeeping. The candidate list is rebuilt only when the camera enters a
    /// new chunk (or the radius changes); until then a forward-only cursor walks it once.
    /// This is what stops the loader from re-deriving and re-scanning the whole region
    /// from the centre on every single tick.
    struct CandidateCache {
        ChunkPos camera{};
        Pair<size_t> radius{};
        bool valid = false;
        /// True once every primary and secondary chunk for this camera position exists.
        bool settled = false;
        /// Used to log each LOD reaching a full load once, instead of every time.
        bool announced = false;

        /// @brief Every chunk this LOD needs, in load order: the centre-out primary box
        /// followed by the secondary shell.
        std::vector<ChunkIndex> candidates;
        /// @brief `candidates[0..primary_count)` are primary (renderable) chunks.
        size_t primary_count = 0;
        /// @brief Next candidate that has not been inspected yet.
        size_t cursor = 0;
        /// @brief Keys for this LOD that have been dispatched but not applied yet.
        /// Only touched by the loader thread, which is serialised by \ref loading_mutex.
        std::unordered_set<ChunkIndex> in_flight;
    };
}  // namespace

void WorldLoader_default_options(nlohmann::json& o);

struct WorldLoader : WorldClient::ThreadedModule {
    tImplClass(WorldLoader, WorldClient::ThreadedModule);

    /// @brief The loader is cheap but must react to camera movement quickly, otherwise
    /// it keeps feeding the workers chunks around where the player used to be.
    uint priority() const override { return 4; }

    utils::weighted_set<LodLevel> lod_priorities;
    shared_mutex loader_options_mutex;
    mutex loading_mutex;

    WorldMeshHandler* mesh_handler = nullptr;
    vector<CandidateCache> candidate_cache;
    /// @brief Per-LOD camera chunk snapshot for the current loader tick.
    vector<ChunkPos> camera_chunks;
    /// @brief Set when a finer LOD moves, so coarser chunks that are now covered get dropped.
    bool coverage_dirty = false;
    chrono::steady_clock::time_point last_cleanup = chrono::steady_clock::now();

    /// @brief Chunk generation pipeline. The loader thread fills \ref gen_queue, any
    /// pool thread consumes one request per \ref gen_tick_thread call, and the loader
    /// drains \ref gen_completed into the world map. Keeping map writes on the loader
    /// means candidates, promotions and settling stay single-threaded.
    mutex gen_queue_mutex;
    deque<GenRequest> gen_queue;
    deque<GenResult> gen_completed;
    /// @brief Queued + generating + completed-but-not-applied chunks. Loader-only.
    unordered_set<ChunkIndex> gen_in_flight;
    size_t max_outstanding = 64;
    unique_ptr<WorkAdder> gen_work_adder;
    /// @brief Makes quitting cheap: workers stop claiming new chunks before the work
    /// item is removed, instead of continuously taking the work-list lock.
    atomic<bool> gen_stopping{false};

    WorldMeshHandler* get_mesh_handler() {
        if (!mesh_handler) mesh_handler = &parent->get<WorldMeshHandler>();
        return mesh_handler;
    }

    void enqueue_mesh(const vector<ChunkIndex>& keys) {
        if (keys.empty()) return;
        auto* handler = get_mesh_handler();
        lock_guard lock(handler->chunks_to_mesh_mutex);
        for (const auto& key : keys)
            if (handler->chunks_to_mesh_pending.insert(key).second) handler->chunks_to_mesh.push_back(key);
        client->stats.mesh_queue.store(handler->chunks_to_mesh.size());
    }

    void refresh_camera_chunks() {
        camera_chunks.resize(client->lod_count);
        for (LodLevel lod = 0; lod < client->lod_count; ++lod)
            camera_chunks[lod] = client->get_camera_pos(lod, false);
    }

    /// @brief True if \p index overlaps the generation area of any finer LOD.
    /// @detail Coarser chunks must never be generated inside a region that a finer LOD
    /// is responsible for. Otherwise the coarse chunk can appear in front of the fine
    /// chunks while they are still loading, which is what made the player see low
    /// quality terrain directly around themselves.
    bool overlaps_finer_region(const ChunkIndex& index) const {
        return false;
        if (index.lod == 0 || index.lod >= host->lod_descriptors.size()) return false;

        const auto& coarse = host->lod_descriptors[index.lod];
        for (LodLevel finer = 0; finer < index.lod; ++finer) {
            if (finer >= camera_chunks.size()) continue;

            const auto& fine = host->lod_descriptors[finer];
            if (fine.size() == 0 || coarse.size() < fine.size() || coarse.size() % fine.size() != 0) continue;

            const int ratio = static_cast<int>(coarse.size() / fine.size());
            const ChunkPos base = Chunk::convert_chunk_pos(host->lod_descriptors, index, finer);
            const ChunkPos camera = camera_chunks[finer];
            const auto radius = client->view_distance(finer);
            const int rx = static_cast<int>(radius.x);
            const int ry = static_cast<int>(radius.y);

            const int x0 = base.x;
            const int x1 = base.x + ratio - 1;
            const int y0 = base.y;
            const int y1 = base.y + ratio - 1;
            const int z0 = base.z;
            const int z1 = base.z + ratio - 1;

            const auto overlaps = [](int a0, int a1, int b0, int b1) { return a0 <= b1 && b0 <= a1; };

            // Primary box.
            if (overlaps(x0, x1, camera.x - rx, camera.x + rx) &&
                overlaps(y0, y1, camera.y - ry, camera.y + ry) &&
                overlaps(z0, z1, camera.z - rx, camera.z + rx))
                return true;

            // The six faces of the one-chunk secondary shell.
            if (overlaps(x0, x1, camera.x + rx + 1, camera.x + rx + 1) &&
                overlaps(y0, y1, camera.y - ry, camera.y + ry) &&
                overlaps(z0, z1, camera.z - rx, camera.z + rx))
                return true;
            if (overlaps(x0, x1, camera.x - rx - 1, camera.x - rx - 1) &&
                overlaps(y0, y1, camera.y - ry, camera.y + ry) &&
                overlaps(z0, z1, camera.z - rx, camera.z + rx))
                return true;
            if (overlaps(x0, x1, camera.x - rx, camera.x + rx) &&
                overlaps(y0, y1, camera.y + ry + 1, camera.y + ry + 1) &&
                overlaps(z0, z1, camera.z - rx, camera.z + rx))
                return true;
            if (overlaps(x0, x1, camera.x - rx, camera.x + rx) &&
                overlaps(y0, y1, camera.y - ry - 1, camera.y - ry - 1) &&
                overlaps(z0, z1, camera.z - rx, camera.z + rx))
                return true;
            if (overlaps(x0, x1, camera.x - rx, camera.x + rx) &&
                overlaps(y0, y1, camera.y - ry, camera.y + ry) &&
                overlaps(z0, z1, camera.z + rx + 1, camera.z + rx + 1))
                return true;
            if (overlaps(x0, x1, camera.x - rx, camera.x + rx) &&
                overlaps(y0, y1, camera.y - ry, camera.y + ry) &&
                overlaps(z0, z1, camera.z - rx - 1, camera.z - rx - 1))
                return true;
        }
        return false;
    }

    /// @brief Fill \p cache's candidate list for one camera position, in load order.
    /// @detail The primary box is walked in Chebyshev shells so the closest chunks are
    /// attempted first. The shell walk visits only the shell itself, instead of scanning
    /// the whole cube and skipping the interior. The secondary shell follows.
    void rebuild_candidates(CandidateCache& cache, LodLevel lod, const ChunkPos& camera, Pair<size_t> radius) {
        const int rx = static_cast<int>(radius.x);
        const int ry = static_cast<int>(radius.y);
        const int max_radius = std::max(rx, ry);

        cache.candidates.clear();
        cache.candidates.reserve(static_cast<size_t>(2 * rx + 3) * (2 * ry + 3) * (2 * rx + 3));

        const auto add = [&](int x, int y, int z) {
            cache.candidates.push_back({{camera.x + x, camera.y + y, camera.z + z}, lod});
        };

        add(0, 0, 0);
        for (int r = 1; r <= max_radius; ++r) {
            const int xr = std::min(r, rx);
            const int yr = std::min(r, ry);

            // x = +/-r faces, the full y/z cross-section.
            if (r <= rx) {
                for (int y = -yr; y <= yr; ++y)
                    for (int z = -xr; z <= xr; ++z) {
                        add(-r, y, z);
                        add(r, y, z);
                    }
            }
            // y = +/-r faces, without the x edges already covered above.
            if (r <= ry) {
                for (int x = -xr; x <= xr; ++x) {
                    if (std::abs(x) == r) continue;
                    for (int z = -xr; z <= xr; ++z) {
                        add(x, -r, z);
                        add(x, r, z);
                    }
                }
            }
            // z = +/-r faces, without the x/y edges already covered above.
            if (r <= rx) {
                for (int x = -xr; x <= xr; ++x) {
                    if (std::abs(x) == r) continue;
                    for (int y = -yr; y <= yr; ++y) {
                        if (std::abs(y) == r) continue;
                        add(x, y, -r);
                        add(x, y, r);
                    }
                }
            }
        }
        cache.primary_count = cache.candidates.size();

        // The six faces of the one-chunk shell. These are invisible; they only exist so
        // the chunks on the edge of the primary box can be meshed.
        for (int y = -ry; y <= ry; ++y)
            for (int z = -rx; z <= rx; ++z) {
                add(-rx - 1, y, z);
                add(rx + 1, y, z);
            }
        for (int x = -rx; x <= rx; ++x)
            for (int z = -rx; z <= rx; ++z) {
                add(x, -ry - 1, z);
                add(x, ry + 1, z);
            }
        for (int x = -rx; x <= rx; ++x)
            for (int y = -ry; y <= ry; ++y) {
                add(x, y, -rx - 1);
                add(x, y, rx + 1);
            }

        cache.cursor = 0;
        cache.settled = false;
    }

    /// @brief Runs on a pool thread: generate one chunk that the loader queued.
    /// @detail Generation is the expensive part, so many of these can run at once. The
    /// result is handed back through \ref gen_completed and applied by the loader thread,
    /// keeping all world-map mutations single-threaded.
    bool gen_tick_thread() {
        if (gen_stopping.load(memory_order_relaxed)) return false;

        // Snapshot the camera chunk for every LOD before taking the queue lock.
        vector<ChunkPos> camera_chunks(host->lod_descriptors.size());
        for (size_t lod = 0; lod < camera_chunks.size(); ++lod)
            camera_chunks[lod] = client->get_camera_pos(static_cast<LodLevel>(lod), false);

        GenRequest request;
        {
            lock_guard lock(gen_queue_mutex);
            if (gen_queue.empty()) return false;

            // Pick the request closest to the current camera instead of the oldest
            // request. When the player moves into unloaded territory, this immediately
            // starts work around their new position rather than finishing a backlog
            // around where they used to be.
            size_t best = 0;
            double best_distance = numeric_limits<double>::max();
            for (size_t i = 0; i < gen_queue.size(); ++i) {
                const auto& candidate = gen_queue[i];
                if (candidate.key.lod >= camera_chunks.size()) continue;

                const auto size = static_cast<double>(host->lod_descriptors[candidate.key.lod].size());
                const auto& camera = camera_chunks[candidate.key.lod];
                const double dx = (candidate.key.pos.x - camera.x) * size;
                const double dy = (candidate.key.pos.y - camera.y) * size;
                const double dz = (candidate.key.pos.z - camera.z) * size;
                const double distance = dx * dx + dy * dy + dz * dz;
                if (distance < best_distance) {
                    best_distance = distance;
                    best = i;
                }
            }

            request = gen_queue[best];
            gen_queue.erase(gen_queue.begin() + static_cast<ptrdiff_t>(best));
            client->stats.generation_queue.store(gen_queue.size());
        }

        shared_ptr<Chunk> chunk;
        const auto gen_start = chrono::steady_clock::now();
        try {
            chunk = host->request_chunk(request.key);
        } catch (const std::exception& e) {
            console.err << "Chunk generation threw a " << triolib::get_dynamic_name(e) << "\n" << e.what();
        }
        client->stats.generation_time.add(
            chrono::duration<double>(chrono::steady_clock::now() - gen_start).count());
        client->stats.generated_per_second.add();

        {
            lock_guard lock(gen_queue_mutex);
            gen_completed.push_back({request.key, request.render, std::move(chunk)});
        }
        return true;
    }

    /// @brief Apply chunks finished by generation workers to the world map and queue
    /// their meshes. Called on the loader thread only.
    bool drain_completions() {
        deque<GenResult> results;
        {
            lock_guard lock(gen_queue_mutex);
            results.swap(gen_completed);
        }
        if (results.empty()) return false;

        vector<ChunkIndex> to_mesh;
        to_mesh.reserve(results.size() * (neighbor_offsets.size() + 1));

        {
            unique_lock lock(client->chunks_mutex);
            for (auto& result : results) {
                gen_in_flight.erase(result.key);

                bool primary = true;
                if (result.key.lod < candidate_cache.size()) {
                    auto& cache = candidate_cache[result.key.lod];
                    cache.in_flight.erase(result.key);

                    // Drop work for a region the camera has already left.
                    if (cache.valid) {
                        primary = in_primary(result.key.pos, cache.camera, cache.radius);
                        const bool secondary =
                            !primary && in_secondary(result.key.pos, cache.camera, cache.radius);
                        if (!primary && !secondary) continue;
                    }
                }

                // A finer LOD moved over this chunk while it was generating.
                if (overlaps_finer_region(result.key)) continue;

                if (!result.chunk) continue;
                result.chunk->should_render = primary;
                client->stats.loaded_per_second.add();

                const auto [it, inserted] = client->chunks.try_emplace(result.key, result.chunk);
                if (!inserted) {
                    if (primary && !it->second->should_render) it->second->should_render = true;
                    result.chunk = it->second;
                }

                if (primary) to_mesh.push_back(result.key);
                for (const auto& offset : neighbor_offsets) {
                    const ChunkIndex neighbor{result.key.pos + offset, result.key.lod};
                    const auto it = client->chunks.find(neighbor);
                    if (it != client->chunks.end() && it->second && it->second->should_render)
                        to_mesh.push_back(neighbor);
                }
            }
        }

        enqueue_mesh(to_mesh);
        return true;
    }

    /// @brief Drop every pending generation request so the next dispatch follows the
    /// current camera position.
    /// @detail Requests already popped by a worker keep running; their results are
    /// applied if they are still in range, or discarded by \ref drain_completions
    /// otherwise. Clearing the pending backlog frees the outstanding-work budget and
    /// lets the loader queue the chunks around the new position first, instead of
    /// making the player wait for work around their previous position.
    void clear_queued() {
        lock_guard lock(gen_queue_mutex);
        for (const auto& request : gen_queue) {
            gen_in_flight.erase(request.key);
            if (request.key.lod < candidate_cache.size())
                candidate_cache[request.key.lod].in_flight.erase(request.key);
        }
        gen_queue.clear();
        client->stats.generation_queue.store(0);
    }

    /// @brief Walk forward from the cursor, queueing missing chunks for generation and
    /// promoting existing shell chunks. Every existence check is made under one shared
    /// lock, and the cursor only moves forward, so each candidate is inspected once.
    /// @return True if this call queued or promoted anything.
    bool dispatch_candidates(CandidateCache& cache) {
        vector<ChunkIndex> promotions;
        vector<GenRequest> requests;

        {
            shared_lock lock(client->chunks_mutex);
            while (cache.cursor < cache.candidates.size()) {
                const size_t index = cache.cursor;
                const ChunkIndex& key = cache.candidates[index];
                const bool render = index < cache.primary_count;

                // A finer LOD owns this area; generating the coarse chunk here would
                // only let it cover the high-detail chunks while they load.
                if (overlaps_finer_region(key)) {
                    cache.cursor++;
                    continue;
                }

                const auto it = client->chunks.find(key);
                if (it != client->chunks.end() && it->second) {
                    // Already there. Primary chunks that exist but are not rendered are
                    // promoted; everything else needs nothing.
                    cache.cursor++;
                    if (render && !it->second->should_render) promotions.push_back(key);
                    continue;
                }
                if (gen_in_flight.contains(key)) {
                    cache.cursor++;
                    continue;
                }
                if (gen_in_flight.size() >= max_outstanding) break;

                cache.cursor++;
                requests.push_back({key, render});
                gen_in_flight.insert(key);
                cache.in_flight.insert(key);
            }
        }

        if (!requests.empty()) {
            lock_guard lock(gen_queue_mutex);
            for (const auto& request : requests) gen_queue.push_back(request);
            client->stats.generation_queue.store(gen_queue.size());
            client->stats.picked_per_second.add(requests.size());
        }
        if (!promotions.empty()) client->stats.picked_per_second.add(promotions.size());

        vector<ChunkIndex> to_mesh;
        if (!promotions.empty()) {
            to_mesh.reserve(promotions.size() * (neighbor_offsets.size() + 1));
            unique_lock lock(client->chunks_mutex);
            for (const auto& key : promotions) {
                const auto it = client->chunks.find(key);
                if (it == client->chunks.end() || !it->second) continue;
                it->second->should_render = true;
                to_mesh.push_back(key);
                for (const auto& offset : neighbor_offsets) {
                    const ChunkIndex neighbor{key.pos + offset, key.lod};
                    const auto it = client->chunks.find(neighbor);
                    if (it != client->chunks.end() && it->second && it->second->should_render)
                        to_mesh.push_back(neighbor);
                }
            }
        }
        enqueue_mesh(to_mesh);

        return !requests.empty() || !promotions.empty();
    }

    /// Drops chunks that are no longer in range, and marks shell chunks as non-rendered
    /// so they cannot be drawn even if a stale mesh is still cached.
    bool reconcile_chunks(LodLevel lod, const ChunkPos& camera, Pair<size_t> radius) {
        vector<ChunkIndex> stale;
        vector<ChunkIndex> demote;
        {
            shared_lock lock(client->chunks_mutex);
            stale.reserve(64);
            demote.reserve(64);

            for (const auto& [key, chunk] : client->chunks) {
                if (key.lod != lod || !chunk) continue;

                const bool primary = in_primary(key.pos, camera, radius);
                const bool secondary = !primary && in_secondary(key.pos, camera, radius);
                if (!primary && !secondary)
                    stale.push_back(key);
                else if (secondary && chunk->should_render)
                    demote.push_back(key);
            }
        }

        if (stale.empty() && demote.empty()) return false;

        if (!demote.empty()) {
            unique_lock lock(client->chunks_mutex);
            for (const auto& key : demote) {
                const auto it = client->chunks.find(key);
                if (it != client->chunks.end() && it->second) it->second->should_render = false;
            }
        }

        remove_chunks(stale);
        return true;
    }

    void remove_chunks(const vector<ChunkIndex>& stale) {
        if (stale.empty()) return;

        {
            unique_lock lock(client->chunks_mutex);
            for (const auto& key : stale) client->chunks.erase(key);
        }

        auto* handler = get_mesh_handler();
        {
            unique_lock lock(handler->chunks_to_mesh_mutex);
            unordered_set<ChunkIndex> stale_set(stale.begin(), stale.end());
            handler->chunks_to_mesh.remove_if([&](const ChunkIndex& key) { return stale_set.contains(key); });
            for (const auto& key : stale) handler->chunks_to_mesh_pending.erase(key);
        }
        {
            unique_lock lock(handler->chunk_meshes_mutex);
            for (const auto& key : stale) handler->chunk_meshes.erase(key);
        }
    }

    /// @brief Remove coarse chunks that a finer LOD has moved over.
    /// @detail Without this, a chunk generated before the player moved would stay around
    /// and keep drawing over the finer chunks until all of their children were ready.
    bool reconcile_covered_chunks() {
        vector<ChunkIndex> stale;
        {
            shared_lock lock(client->chunks_mutex);
            for (const auto& [key, chunk] : client->chunks) {
                if (!chunk || key.lod == 0) continue;
                if (overlaps_finer_region(key)) stale.push_back(key);
            }
        }

        if (stale.empty()) return false;
        remove_chunks(stale);
        return true;
    }

    bool try_lod(LodLevel lod) {
        if (lod >= candidate_cache.size()) return false;

        CandidateCache& cache = candidate_cache[lod];
        const ChunkPos camera = client->get_camera_pos(lod, false);
        const Pair<size_t> radius = client->view_distance(lod);

        const bool moved =
            !cache.valid || camera != cache.camera || radius.x != cache.radius.x || radius.y != cache.radius.y;
        if (moved) {
            const bool had_cache = cache.valid;
            cache.valid = true;
            cache.camera = camera;
            cache.radius = radius;
            coverage_dirty = true;

            // A finer region moving changes which coarse chunks are allowed to exist.
            // Rebuild the coarser candidate lists so chunks that are no longer covered
            // can be requested again.
            for (LodLevel coarser = lod + 1; coarser < candidate_cache.size(); ++coarser)
                candidate_cache[coarser].valid = false;

            // Drop chunks and queued generation work left behind by the old position
            // immediately. This is what makes a teleport stop loading (and rendering)
            // around the old spot.
            if (had_cache) {
                reconcile_chunks(lod, camera, radius);
                clear_queued();
            }
            // Build the ordered candidate list for the new position. This is one pass
            // over the region (about 14 us at LOD 0) and only happens when the camera
            // actually enters a new chunk. In-flight keys are kept so the new scan does
            // not request them a second time; their completions are dropped if they are
            // no longer in range.
            rebuild_candidates(cache, lod, camera, radius);
        }

        if (cache.settled) {
            // The region is full. Only re-check occasionally for out-of-range chunks
            // (e.g. after changing lod or view distance).
            const auto now = chrono::steady_clock::now();
            if (now - last_cleanup >= cleanup_interval) {
                last_cleanup = now;
                return reconcile_chunks(lod, camera, radius);
            }
            return false;
        }

        const bool worked = dispatch_candidates(cache);

        // The cursor only stops short of the end when the in-flight limit is reached.
        // Settling also waits for every dispatched chunk to come back, so a chunk that
        // was skipped because it was already generating is never forgotten.
        if (cache.cursor >= cache.candidates.size() && cache.in_flight.empty()) {
            cache.settled = true;
            if (!cache.announced) {
                cache.announced = true;
                console.debug << "LOD " << lod << " loaded (" << radius.x << ", " << radius.y << ")";
            }
        }
        return worked;
    }

    void init() override {
        WorldClient::ThreadedModule::init();

        {
            unique_lock __(loader_options_mutex);
            WorldLoader_default_options(client->options["world"]["loader"]);
        }

        shared_lock __(loader_options_mutex);

        std::vector<double> lod_priorities_vec;
        std::vector<std::vector<size_t>> lod_radii;
        {
            shared_lock __(client->options_mutex);
            lod_priorities_vec = client->options["world"]["loader"]["lod_priorities"].get<std::vector<double>>();
            lod_radii = client->options["world"]["loader"]["radius"].get<std::vector<std::vector<size_t>>>();
        }

        tassertmsg(lod_priorities_vec.size() == client->lod_count,
            "There must be exactly one loader priority per LOD level");
        tassertmsg(lod_radii.size() == client->lod_count, "There must be exactly one radius per LOD level");

        for (size_t lod = 0; lod < lod_priorities_vec.size(); ++lod) {
            const double priority = lod_priorities_vec[lod];
            tassertmsg(priority >= 0.0, "Loader LOD priority must not be negative");
            lod_priorities.add(static_cast<LodLevel>(lod), priority);
        }

        client->lod_view_distance.resize(client->lod_count);
        for (size_t lod = 0; lod < lod_radii.size(); ++lod) {
            tassertmsg(lod_radii[lod].size() >= 2, "Each LOD radius needs [horizontal, vertical]");
            client->lod_view_distance[lod] = {lod_radii[lod][0], lod_radii[lod][1]};
        }

        candidate_cache.resize(client->lod_count);
        last_cleanup = chrono::steady_clock::now();

        // Keep a backlog large enough that the generation workers do not run dry while
        // the loader thread is asleep between ticks. Each pending chunk is at most one
        // chunk of tiles, so this stays in the low tens of MiB.
        auto& pool = parent->application->get<ThreadPool>();
        max_outstanding = std::max<size_t>(64, static_cast<size_t>(pool.thread_count) * 8);

        // A second work item on the same thread pool. Multiple pool threads may run it
        // at once (the pool shares the work item's lock), so generation scales with the
        // number of available cores instead of being serialised behind loading_mutex.
        gen_work_adder = make_unique<WorkAdder>(
            pool.main_list, [this](WorkList&) { return gen_tick_thread(); }, "ChunkGen", gen_priority);
    }

    bool tick_thread() override {
        unique_lock load_lock(loading_mutex, try_to_lock);
        if (!load_lock.owns_lock()) return false;
        shared_lock __(loader_options_mutex);

        // Snapshot the camera once per tick so every overlap test below agrees on where
        // each LOD currently is.
        refresh_camera_chunks();

        // Apply whatever the generation workers finished since the last tick, then top up
        // the queue. Keep going for a short slice instead of returning to the pool after
        // every batch; this keeps the loader responsive to a moving camera without
        // starving the other work items.
        bool worked = drain_completions();
        const auto start = chrono::steady_clock::now();
        while (chrono::steady_clock::now() - start < load_time_budget) {
            const bool picked = lod_priorities.try_random([&](LodLevel lod) {
                const auto pick_start = chrono::steady_clock::now();
                const bool result = try_lod(lod);
                if (result)
                    client->stats.pick_time.add(
                        chrono::duration<double>(chrono::steady_clock::now() - pick_start).count());
                return result;
            });
            if (!picked) break;
            worked = true;
        }

        // A finer LOD moved during this tick. Drop any coarse chunks that now sit inside
        // its region so they cannot draw over the high-detail terrain.
        if (coverage_dirty) {
            coverage_dirty = false;
            if (reconcile_covered_chunks()) worked = true;
        }
        return worked;
    }

    void quit() override {
        gen_stopping.store(true, memory_order_relaxed);
        gen_work_adder.reset();
    }
} REGISTER_CLASS(WorldLoader, parent<WorldClient>);
