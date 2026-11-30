#include <world/blocks/main.hpp>
#include <world/blocks/templates/full_block.hpp>

namespace minecraft {
    struct grass__Block : virtual Block, virtual Blocks::FullBlock<true> {
        grass__Block() { hardness = 1.5f; }
        blockDef(grass__Block);
    } RESENTRY(grass__Block, "minecraft:grass_block", "minecraft:grass_block");
}  // namespace minecraft
