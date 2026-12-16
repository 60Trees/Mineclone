/**
 * @file loop.cpp
 * @brief The meshing loop implementaiton
 * @author 60Trees_ (github.com/60Trees)
 * @detail
 * This file is responsible for actually scheduling
 * the meshing of chunks. It works on a multithreaded
 * basis
 */

#include "main.hpp"
#include "triolib.hpp"
#include <algorithm>
#include <chrono>
#include <limits>
#include <mutex>
#include <optional>
#include <vector>
#include <world/shared.hpp>

using namespace std;

// Properly handles the thread pool for the meshing loop.
// Does not actually contian any meshing code, just calls it
struct WorldMeshHandlerImpl : WorldMeshHandler {
    tImplClass(WorldMeshHandlerImpl, WorldMeshHandler);
    WorldMesher* mesher = nullptr;
    uint64_t mesh_revision = 0;

    void init() override {
        WorldClient::ThreadedModule::init();
        mesher = &parent->get<WorldMesher>();
    }

    uint priority() const override { return 8; }

    bool tick_thread() override {
        // Multiple pool threads may mesh different chunks at the same time. Each one
        // pops its own chunk from the queue and only takes shared locks on the chunks
        // it reads, so meshing scales with the number of available cores.

        // Grab everything we need while holding the chunk map lock, then release it so
        // the loader is not blocked for the whole meshing operation. The shared_ptrs
        // keep the chunks alive.
        optional<ChunkIndex> work;
        shared_ptr<Chunk> own_chunk;
        array<shared_ptr<Chunk>, 6> neighbors;
        {
            shared_lock lock(client->chunks_mutex);
            work = get_work();
            if (!work) return false;

            const auto it = client->chunks.find(*work);
            if (it == client->chunks.end() || !it->second) return false;
            own_chunk = it->second;

            size_t i = 0;
            for (const auto offset : neighbor_offsets) {
                const auto neighbor = client->chunks.find(ChunkIndex{work->pos + offset, work->lod});
                if (neighbor != client->chunks.end() && neighbor->second) neighbors[i] = neighbor->second;
                i++;
            }
        }

        // Lock the chunks we are reading. Missing neighbours are allowed: they are
        // treated as empty space, and this chunk is re-queued when the neighbour appears.
        // Several pool threads mesh at once, and two adjacent chunks reference each
        // other's mutexes, so acquire every lock in a global order to avoid a deadlock.
        vector<shared_mutex*> mutexes;
        mutexes.reserve(neighbors.size() + 1);
        mutexes.push_back(&own_chunk->mutex);
        for (const auto& neighbor : neighbors)
            if (neighbor) mutexes.push_back(&neighbor->mutex);
        std::sort(mutexes.begin(), mutexes.end());
        mutexes.erase(std::unique(mutexes.begin(), mutexes.end()), mutexes.end());

        vector<shared_lock<shared_mutex>> locks;
        locks.reserve(mutexes.size());
        for (auto* mutex : mutexes) locks.emplace_back(*mutex);

        mesh_chunk(*work, own_chunk, neighbors);

        return true;
    }

    constexpr static array<ChunkPos, 6> neighbor_offsets = {
        ChunkPos{0, 1, 0},   // up
        ChunkPos{0, -1, 0},  // down
        ChunkPos{0, 0, 1},   // north
        ChunkPos{0, 0, -1},  // south
        ChunkPos{1, 0, 0},   // east
        ChunkPos{-1, 0, 0},  // west
    };

    // Meshes the chunk and puts the result in \ref chunk_meshes.
    // locks: chunk_meshes_mutex (unique)
    void mesh_chunk(
        ChunkIndex work, const shared_ptr<Chunk>& own_chunk, const array<shared_ptr<Chunk>, 6>& neighbors) {
        const auto start = chrono::steady_clock::now();
        ChunkMesh result = mesher->mesh_chunk(work, own_chunk, neighbors);
        const auto elapsed = chrono::duration<double>(chrono::steady_clock::now() - start).count();

        uint64_t revision = 0;
        {
            unique_lock lock(chunk_meshes_mutex);
            revision = ++mesh_revision;
            result.revision = revision;
            chunk_meshes[work] = std::move(result);
        }

        client->stats.meshed_per_second.add();
        client->stats.record_mesh(work, elapsed, revision);
    }

    // Pops the next chunk that still exists off the queue.
    // locks: chunks_to_mesh_mutex
    // caller must hold a shared lock on chunks_mutex
    optional<ChunkIndex> get_work() {
        lock_guard lock(chunks_to_mesh_mutex);
        while (!chunks_to_mesh.empty()) {
            const ChunkIndex candidate = chunks_to_mesh.front();
            chunks_to_mesh.pop_front();
            chunks_to_mesh_pending.erase(candidate);

            const auto it = client->chunks.find(candidate);
            if (it != client->chunks.end() && it->second) {
                client->stats.mesh_queue.store(chunks_to_mesh.size());
                return candidate;
            }
        }
        client->stats.mesh_queue.store(0);
        return nullopt;
    }
} REGISTER_CLASS(WorldMeshHandlerImpl, impl<WorldMeshHandler>, parent<WorldClient>);
