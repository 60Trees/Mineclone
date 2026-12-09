#include <world/blocks/main.hpp>
#include <world/blocks/templates/full_block.hpp>

namespace minecraft {
    struct Stone : virtual Block, virtual Blocks::FullBlock {
        Stone() : Blocks::FullBlock(true) { hardness = 1.5f; }
        blockDef(Stone);
    } RESENTRY(Stone, "minecraft:stone", "minecraft:block");
}  // namespace minecraft
