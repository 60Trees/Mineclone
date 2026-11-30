#include <world/blocks/main.hpp>
#include <world/blocks/templates/breakable.hpp>
#include <world/blocks/templates/placeable.hpp>

namespace minecraft {
    struct grass__Block : virtual Block, Blocks::Breakable, Blocks::Placeable {
        grass__Block() { hardness = 1.5f; }
        blockDef(grass__Block);
    } RESENTRY(grass__Block, "minecraft:grass_block", "minecraft:grass_block");
}  // namespace minecraft
