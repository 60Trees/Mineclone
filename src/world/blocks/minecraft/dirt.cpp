#include <world/blocks/main.hpp>
#include <world/blocks/templates/full_block.hpp>

namespace minecraft::Blocks {
    struct Dirt : virtual Block, virtual FullBlock {
        Dirt() : FullBlock(true) { hardness = 1.5f; }
        blockDef(Dirt);
    } RESENTRY(Dirt, "minecraft:dirt", "minecraft:block");
}  // namespace minecraft
