#include <world/blocks/main.hpp>

namespace minecraft::Blocks {
    struct Air : virtual Block {
        Air() {}
        blockDef(Air);
        virtual VoxelShape get_outline_shape(BlockState&) const override { return VoxelShape{1, {}}; }
        virtual VoxelShape get_collision_shape(BlockState&, const Entity*) const override { return VoxelShape{1, {}}; }
    } RESENTRY(Air, "minecraft:air", "minecraft:block");
}  // namespace minecraft::Blocks
