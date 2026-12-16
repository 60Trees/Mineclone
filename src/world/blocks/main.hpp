#pragma once

#include "block_data.hpp"
#include <registry/registry.hpp>

#include "base/resources.hpp"
#include <vector>
#include "triolib.hpp"

/**
 * @brief The main block class, where all blocks inherit from.
 *
 * @detail An example of this:
 *
 * ```cpp
 * struct Stone : virtual Block, virtual Blocks::FullBlock<true> {
 *     blockDef(Stone);
 * } RESENTRY(Stone, "minecraft:stone", "minecraft:block");
 * ```
 *
 * @note Please extend virtually, e.g `struct MyBlock : virtual Block { ... }` to avoid diamond inheritance issues.
 */
struct BlockRegistry : Registry {
    tImplClass(BlockRegistry, Registry);

    std::string get_regid() const override { return "minecraft:block"; }
};

struct VoxelShape {
    // One block = ?? of these units
    uint scale = 1;
    std::vector<std::array<uint, 3>> voxels{};
    // e.g scale = 3, and voxels is a box between 0,0,0 and 3,3,3 would be a full cube
    // helps avoid float precision issues
    // empty voxels = air
};

struct Block;
struct Entity;
struct BlockState;

struct Block : RegEntry {
    using RegEntry::RegEntry;

    virtual ~Block() = default;

    std::vector<BlockDataEntry> block_data;

    uint16_t current_data = 0;

    inline uint16_t get_default_data() {
        uint16_t retval;
        BlockDataModifier m(retval, block_data);
        m.reset_to_default();
        return retval;
    }

    virtual VoxelShape get_outline_shape(BlockState& self) const = 0;
    virtual VoxelShape get_collision_shape(BlockState& self, const Entity* entity = nullptr) const = 0;

    template <typename T>
    inline const T* to() const noexcept {
        return dynamic_cast<const T*>(this);
    };

    /// @brief The blockstate JSON that selects this block's model(s).
    /// @return For example, `assets/minecraft/blockstates/stone.json`.
    virtual std::string get_blockstate() const {
        return ResourceHandler::format_identifier(name, "assets/{0}/blockstates/{1}.json");
    }

    /// @brief The fallback model used when the blockstate is unavailable.
    /// @return For example, `assets/minecraft/models/block/stone.json`.
    virtual std::string get_block_model() const {
        return ResourceHandler::format_identifier(name, "assets/{0}/models/block/{1}.json");
    }
};

#define blockDef(classname) \
    __tClass;               \
    classname(std::string entry_name, RegistryUint entry_id) : Block(std::move(entry_name), entry_id) {}
