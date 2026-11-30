#include <world/blocks/main.hpp>
#include <world/blocks/templates/full_block.hpp>

namespace minecraft {
    struct stone__Block : virtual Block, virtual Blocks::FullBlock<true> {
        stone__Block() { hardness = 1.5f; }
        blockDef(stone__Block);
    } RESENTRY(stone__Block, "minecraft:stone", "minecraft:block");
}  // namespace minecraft
