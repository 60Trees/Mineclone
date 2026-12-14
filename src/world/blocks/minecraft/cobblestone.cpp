#include <world/blocks/main.hpp>
#include <world/blocks/templates/full_block.hpp>

namespace minecraft {
    struct Cobblestone : virtual Block, virtual Blocks::FullBlock {
        Cobblestone() : Blocks::FullBlock(true) { hardness = 1.5f; }
        blockDef(Cobblestone);
    } RESENTRY(Cobblestone, "minecraft:cobblestone", "minecraft:block");
}  // namespace minecraft
