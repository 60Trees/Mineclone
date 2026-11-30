#include <world/blocks/main.hpp>
#include <world/blocks/templates/full_block.hpp>

namespace minecraft {
    struct dirt__Block : virtual Block, virtual Blocks::FullBlock<true> {
        dirt__Block() { hardness = 1.5f; }
        blockDef(dirt__Block);
    } RESENTRY(dirt__Block, "minecraft:dirt", "minecraft:block");
}  // namespace minecraft
