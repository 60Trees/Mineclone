#pragma once

#include <world/blocks/main.hpp>
#include <world/entities/main.hpp>
#include <world/items/main.hpp>
#include <world/server/main.hpp>

/// @brief A collection of blocks or block templates
namespace minecraft::Blocks {
    /// @brief A block that can be broken. Includes all the necessary
    /// logic (e.g hardness, which tool is best, loot table when broekn, etc.)
    struct Breakable : virtual Block {
        float hardness = 1.0f;

        /// @brief How long it will take (in seconds) to break this block
        /// @param editor The world editor to use for block data.
        /// @param coord The coordinates of the block to break. Can be nullptr
        /// @param entity The entity that is breaking the block. Can be nullptr
        /// @param item The item that is being used to break the block. Can be nullptr. Nullptr = speed when mined by
        /// hand
        /// @return Negative, NaN or infinite values will mean not breakable.
        virtual float mining_speed(
            const BlockState& self, WorldEditor& editor, const BlockCoord* coord, const Entity* entity, const Item* item) const {
            return hardness;
        }
        /// @brief What to do when the block is broken. By default, it will be replaced with air.
        virtual void on_break(
            BlockState& self, WorldEditor& editor, const BlockCoord& coord, Entity* entity = nullptr) {
            editor.set_tile_at(
                coord, {editor.server.application->get_subapp<RegistryList>().getmod<BlockRegistry>().get_index(
                            "minecraft:air"),
                           0});
        }
    };
}  // namespace minecraft::Blocks
