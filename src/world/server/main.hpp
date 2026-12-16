/**
 * @file world/server/main.hpp
 * @brief The server interface of the world
 * @author 60Trees_ (github.com/60Trees)
 * @detail
 * This file is responsible for defining the interface
 * for the server side implementation.
 */

#pragma once

#include <glm/ext/vector_float3.hpp>
#include <mutex>
#include <string>
#include <triolib.hpp>
#include <utils/position.hpp>
#include <world/shared.hpp>

struct Bubble {
    BigPos origin;
    std::string owner;
};

/// @brief The coordinates of a block.
struct FloatCoord {
    BigPos offset;
    glm::vec3 local;
};

struct WorldServer;

/// @brief Global API for editing blocks
struct WorldEditor {
    WorldEditor(WorldServer& server) : server(server) {}
    virtual ~WorldEditor() = default;

    WorldServer& server;

    virtual void set_tile_at(const BlockCoord& coord, Tile tile) = 0;
    virtual Tile get_tile_at(const BlockCoord& coord) = 0;
    virtual bool has_data_at(const BlockCoord& coord) = 0;
    virtual nlohmann::json& data_at(const BlockCoord& coord) = 0;
    /**
     * @brief Ensures some blocks are loaded
     * @detail
     * \ref radius = 0 loads the chunk of the block
     * \ref radius = 1 loads a 3x3 square around the block
     * \ref radius = 2 loads a 5x5 square around the block
     * etc
     */
    virtual void load_chunks_around(const BlockCoord& coord, uint radius = 1) = 0;
};


/// @brief The main world server interface.
struct WorldServer : triolib::BaseClass {
    tImplClass(WorldServer, triolib::BaseClass);

    /// @brief Gets a chunk from the server. Can be called from any thread
    /// @note Hangs the calling thread until the chunk is available.
    /// Can return nullptr if the server is not bothered to send it
    virtual std::shared_ptr<Chunk> request_chunk(ChunkIndex index) = 0;

    virtual WorldEditor& get_world_editor() = 0;

    std::vector<LodDescriptor> lod_descriptors;
    Camera render_camera;
    Camera camera;
    std::mutex camera_mutex;
    Bubble bubble;
};
