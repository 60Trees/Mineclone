/**
 * @file world/server/main.cpp
 * @brief The server implementation of the world
 * @author 60Trees_ (github.com/60Trees)
 * @detail
 * The server implementation of the world is responsible
 * for generating chunks and sending them to the client.
 * This code can be swapped out for a singleplayer world
 * or something that sends packets to a server and stuff
 *
 * Currently, it is a bare-bones server that does not care
 * about the block state. All it does is generate chunks and
 * send them to the chunks.
 */

#include "main.hpp"

#include <world/server/worldgen/main.hpp>
#include <triolib.hpp>
#include "world/server/editor/main.hpp"

std::vector<LodDescriptor> get_default_lod_descriptors();

using namespace std;

struct TestServerImpl : WorldServer {
    tImplClass(TestServerImpl, WorldServer);
    shared_ptr<Chunk> request_chunk(ChunkIndex index) override {
        if (index.lod >= lod_descriptors.size()) return nullptr;
        auto chunk = make_shared<Chunk>(get<WorldGen>().generate_chunk(index));
        chunk->tiles.try_compress();
        return chunk;
    }

    void init() override {
        // All LODs keep the same number of tiles per chunk; `scale` grows the chunk in
        // world units. LOD 1 therefore covers 2x2x2 = 8 LOD 0 chunks, LOD 2 covers 8
        // LOD 1 chunks, etc.
        lod_descriptors = get_default_lod_descriptors();
        tassertmsg(is_valid(lod_descriptors), "Invalid LOD descriptor list");
        triolib::BaseClass::init();
    }

    WorldEditor& get_world_editor() override { return get<WorldEditorProvider>().get_world_editor(); }
} REGISTER_CLASS(TestServerImpl, impl<WorldServer>);

void BlockState::create_blockdata(WorldEditor& e, BlockCoord p) { blockdata = &e.data_at(p); }
