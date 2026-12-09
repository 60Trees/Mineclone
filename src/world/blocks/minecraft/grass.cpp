#include <world/blocks/main.hpp>
#include <world/blocks/templates/full_block.hpp>

namespace minecraft::Blocks {
    struct Grass : virtual Block, virtual FullBlock {
        Grass() : FullBlock(true) { hardness = 1.5f; }
        blockDef(Grass);
    } RESENTRY(Grass, "minecraft:grass_block", "minecraft:grass_block");
}  // namespace minecraft::Blocks
