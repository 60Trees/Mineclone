#pragma once

#include <world/blocks/main.hpp>
#include <world/entities/entity.hpp>
#include <world/items/main.hpp>

namespace minecraft::Items {
    /**
     * @brief A template for a full block.
     */
    struct RightClickable : virtual Block {
        virtual ~RightClickable() = default;
        virtual void on_right_click_block(WorldEditor& editor, Entity& entity, const FloatCoord& coord) = 0;
    };
}  // namespace minecraft::Items
