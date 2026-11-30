#pragma once

#include <world/blocks/main.hpp>
#include <world/entities/entity.hpp>
#include <world/blocks/templates/breakable.hpp>
#include <world/blocks/templates/placeable.hpp>

namespace minecraft::Blocks {
    /**
     * @brief A template for a full block.
     */
    template <bool collidable = true>
    struct FullBlock : virtual Block, virtual Breakable, virtual Placeable {
        virtual ~FullBlock() = default;
        virtual VoxelShape get_outline_shape() const override { return VoxelShape{1, {{{0, 0, 0}, {1, 1, 1}}}}; }
        virtual VoxelShape get_collision_shape() const override {
            if constexpr (collidable) {
                return VoxelShape{1, {{{0, 0, 0}, {1, 1, 1}}}};
            } else {
                return VoxelShape{1, {}};
            }
        }
    };
}  // namespace minecraft::Blocks
