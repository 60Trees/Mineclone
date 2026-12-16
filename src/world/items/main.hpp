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
    tImplClass(ItemRegistry, Registry);

    std::string get_regid() const override { return "minecraft:item"; }
};

struct Item : RegEntry {
    using RegEntry::RegEntry;

    virtual ~Item() = default;

    virtual uint max_stack_size() const = 0;

    template <typename T>
    inline const T* to() const noexcept {
        return dynamic_cast<const T*>(this);
    };
};

#define itemDef(classname) \
    __tClass;              \
    classname(std::string entry_name, RegistryUint entry_id) : Item(std::move(entry_name), entry_id) {}

struct ItemState {
    Item* type;
    nlohmann::json* data;
};
