#include <world/blocks/main.hpp>

namespace minecraft {
    struct air__Block : Block {
        air__Block() {}
        blockDef(air__Block);
    } RESENTRY(air__Block, "minecraft:air", "minecraft:block");
}  // namespace minecraft
