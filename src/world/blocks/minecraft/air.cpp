#include <world/blocks/main.hpp>

namespace minecraft {
    struct air__Block : Block {
        air__Block() {}
        blockDef(air__Block);
        virtual VoxelShape get_outline_shape() const override { return VoxelShape{1, {}}; }
        virtual VoxelShape get_collision_shape() const override { return VoxelShape{1, {}}; }
    } RESENTRY(air__Block, "minecraft:air", "minecraft:block");
}  // namespace minecraft
