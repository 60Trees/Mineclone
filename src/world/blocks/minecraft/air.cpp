#include <world/blocks/main.hpp>

namespace minecraft {
    struct Air : Block {
        Air() { solid = false; }
        blockDef(Air);
    } RESENTRY(Air, "minecraft:air", "minecraft:block");
}  // namespace minecraft
