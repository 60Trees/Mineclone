#include <world/blocks/main.hpp>
#include <world/blocks/templates/breakable.hpp>
#include <world/blocks/templates/placeable.hpp>

namespace minecraft {
    struct stone__Block : virtual Block, Blocks::Breakable, Blocks::Placeable {
        stone__Block() { hardness = 1.5f; }
        blockDef(stone__Block);
    } RESENTRY(stone__Block, "minecraft:stone", "minecraft:block");
}  // namespace minecraft
