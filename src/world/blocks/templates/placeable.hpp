#pragma once

#include <world/blocks/main.hpp>
#include <world/entities/main.hpp>
#include <world/server/main.hpp>

/// @brief A collection of blocks or block templates
namespace minecraft::Blocks {
    /// @brief A block that can be placed down. Contains all the
    /// necessary logic (e.g its gui item, placement rules, etc.)
    struct Placeable : virtual Block {
        /// @brief Whether or not a certain entity can place this block. By default, all entities can place it.
        virtual bool can_place(WorldEditor& editor, const BlockCoord& coord, Entity* entity) const { return true; }

        /// @brief Whether or not a certain block can override this block. By default, no blocks can override it.
        /// For example, placing a block on some short grass will override it.
        /// @param editor The world editor to use for block data.
        /// @param other_block The block that is trying to override this block.
        /// @param coord The coordinates of the block to override. Can be nullptr
        /// @param entity The entity that is trying to override the block. Can be nullptr
        virtual bool can_get_overriden(
            WorldEditor& editor, Block& other_block, const BlockCoord* coord, Entity* entity) const {
            return false;
        }
        /// @brief What to do when the block is placed. By default, it will be placed at the given coordinates.
        /// @param editor The world editor to use for block data.
        /// @param coord The coordinates of the block to place.
        virtual void on_place(WorldEditor& editor, const BlockCoord& coord) {
            editor.set_tile_at(coord, {get_residx(), get_default_data()});
        }
    };
}  // namespace minecraft::Blocks
