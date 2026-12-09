#pragma once

#include <registry/registry.hpp>

#include "base/resources.hpp"
#include <vector>
#include "triolib.hpp"

/**
 * @brief The main item class, where all items inherit from.

 * @detail An example of this:
 *
 * ```cpp
 * struct Diamond : virtual Item {
 *     itemDef(Diamond);
 * } RESENTRY(Diamond, "minecraft:stone", "minecraft:item");
 * ```
 *
 * @note Extend virtually, e.g `struct MyItem : virtual Item { ... }` to avoid diamond inheritance issues.
 */
struct ItemRegistry : Registry {
    tClass;

    std::string get_regid() const override { return "minecraft:item"; }
};

struct Item : RegistryEntry {
    virtual ~Item() = default;
    virtual std::string vname() const { return get_dynamic_name(*this); }

    virtual uint max_stack_size() const = 0;

    template <typename T>
    inline const T* to() const noexcept {
        return dynamic_cast<const T*>(this);
    };
};

#define itemDef(classname)                                              \
    tClass;                                                             \
    virtual IdentifierView get_resid() const override { return resid; } \
    virtual RegistryUint get_residx() const override { return resindex; }

struct ItemState {
    Item* type;
    nlohmann::json* data;
};

