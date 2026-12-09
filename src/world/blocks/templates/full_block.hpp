#pragma once

#include <world/blocks/main.hpp>
#include <world/entities/entity.hpp>
#include <world/blocks/templates/breakable.hpp>
#include <world/blocks/templates/placeable.hpp>

namespace minecraft::Blocks {
    /**
     * @brief A template for a full block.
     */
    struct FullBlock : virtual Block, virtual Breakable, virtual Placeable {
        virtual ~FullBlock() = default;
        FullBlock(bool collidable = true) : collidable(collidable) {}
        bool collidable = true;
        virtual VoxelShape get_outline_shape(BlockState& self) const override {
            return VoxelShape{1, {{{0, 0, 0}, {1, 1, 1}}}};
        }
        virtual VoxelShape get_collision_shape(BlockState& self, const Entity* entity = nullptr) const override {
            if (collidable) {
                return VoxelShape{1, {{{0, 0, 0}, {1, 1, 1}}}};
            } else {
                return VoxelShape{1, {}};
            }
        }
    };
}  // namespace minecraft::Blocks
