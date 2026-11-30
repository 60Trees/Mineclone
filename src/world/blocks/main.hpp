#pragma once

#include <registry/registry.hpp>

#include <world/server/main.hpp>
#include "base/resources.hpp"
#include "triolib.hpp"

/**
 * @brief The main block class, where all blocks inherit from.
 *
 * @detail An example of this:
 *
 * ```cpp
 * struct Stone : virtual Block, Blocks::Breakable, Blocks::Placeable {
 *     blockDef(Stone);
 * } RESENTRY(Stone, "minecraft:stone", "minecraft:block");
 * ```
 *
 * @note Please extend virtually, e.g `struct MyBlock : virtual Block { ... }` to avoid diamond inheritance issues.
 */
struct BlockRegistry : Registry {
    tClass;

    std::string get_regid() const override { return "minecraft:block"; }
};

struct Block : RegistryEntry {
    virtual ~Block() = default;
    virtual std::string vname() const { return get_dynamic_name(*this); }

    template <typename T>
    inline const T* to() const noexcept {
        return dynamic_cast<const T*>(this);
    };

    /// @brief The blockstate JSON that selects this block's model(s).
    /// @return For example, `assets/minecraft/blockstates/stone.json`.
    virtual std::string get_blockstate() const {
        return ResourceHandler::format_identifier(resid, "assets/{0}/blockstates/{1}.json");
    }

    /// @brief The fallback model used when the blockstate is unavailable.
    /// @return For example, `assets/minecraft/models/block/stone.json`.
    virtual std::string get_block_model() const {
        return ResourceHandler::format_identifier(resid, "assets/{0}/models/block/{1}.json");
    }
};

#define blockDef(classname)                                             \
    tClass;                                                             \
    virtual IdentifierView get_resid() const override { return resid; } \
    virtual RegistryUint get_residx() const override { return resindex; }
