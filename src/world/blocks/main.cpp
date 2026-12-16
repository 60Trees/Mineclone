#include "main.hpp"

struct BlockRegistryImpl : BlockRegistry {
    tImplClass(BlockRegistryImpl, BlockRegistry);
    registryClass("minecraft:block");
} REGISTRY(BlockRegistryImpl);
