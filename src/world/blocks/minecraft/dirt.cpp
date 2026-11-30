#include <world/blocks/main.hpp>
#include <world/blocks/templates/breakable.hpp>
#include <world/blocks/templates/placeable.hpp>

namespace minecraft {
    struct dirt__Block : virtual Block, Blocks::Breakable, Blocks::Placeable {
        dirt__Block() { hardness = 1.5f; }
        blockDef(dirt__Block);
    } RESENTRY(dirt__Block, "minecraft:dirt", "minecraft:block");
}  // namespace minecraft
