/**
 * @file registry/registry.hpp
 * @brief A system for registering and managing various
 * stuff. See details
 * @author 60Trees_ (github.com/60Trees)
 * @details
 * This is very complicated, and I will try my best explaining it.
 * It lets me make these registerable objects (e.g blocks / items).
 * TODO: Explain more
 */

#pragma once

#include <triolib.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <boost/bimap.hpp>

using RegistryUint = uint16_t;
constexpr static RegistryUint RegistryNull = std::numeric_limits<RegistryUint>::max();
constexpr static RegistryUint RegistryBegin = 0;
static_assert(std::is_unsigned<RegistryUint>::value, "RegistryUint must be unsigned");

using Identifier = std::string;
using IdentifierView = std::string_view;

struct RegEntry {
    virtual ~RegEntry() = default;
    virtual std::string vname() const { return triolib::get_dynamic_name(*this); }

    RegEntry() : id(RegistryNull) {}
    RegEntry(std::string name, RegistryUint id) : name(std::move(name)), id(id) {}

    /// @brief The identifier of this entry, e.g `minecraft:stone`.
    virtual IdentifierView get_resid() const { return name; }
    /// @brief The index of this entry within its registry.
    virtual RegistryUint get_residx() const { return id; }

    const std::string name;
    const RegistryUint id;
};

/// @brief Kept as an alias for code written before the registry rewrite.
using RegistryEntry = RegEntry;

using RegEntryFactory = std::shared_ptr<RegEntry> (*)(std::string&& name, RegistryUint id);

struct Registry : triolib::BaseClass {
    tImplClass(Registry, triolib::BaseClass);

    bool enabled = false;

    /// @brief For example, `minecraft:block`.
    std::string name;

    /// @brief Reserved indices for this registry, supplied by the world before it is enabled.
    boost::bimap<std::string, RegistryUint> reservations{};

    /// @brief The identifier of this registry, e.g `minecraft:block`.
    virtual std::string get_regid() const = 0;

    void init() override;
    void loop() override final {}
    void quit() override;

    /// @brief For example, if a world stores grass blocks as #4, then put {4, "grass"} in the reservations map.
    /// @note Disabled if already enabled.
    virtual void enable(const boost::bimap<std::string, RegistryUint>& reservations);

    virtual RegistryUint get_id(
        const std::string& name, const boost::bimap<std::string, RegistryUint>& reservations) const;

    /// @brief Disables the registry, clearing all entries.
    virtual void disable();

    inline RegEntry& operator[](std::string_view key) { return *entries_name.at(std::string(key)); }
    inline const RegEntry& operator[](std::string_view key) const { return *entries_name.at(std::string(key)); }
    inline RegEntry& operator[](RegistryUint key) { return *entries_uint.at(key); }
    inline const RegEntry& operator[](RegistryUint key) const { return *entries_uint.at(key); }

    inline bool has_entry(std::string_view key) const { return entries_name.contains(std::string(key)); }
    inline bool has_entry(RegistryUint key) const { return entries_uint.contains(key); }

    inline RegEntry& get_entry(std::string_view key) { return *entries_name.at(std::string(key)); }
    inline const RegEntry& get_entry(std::string_view key) const { return *entries_name.at(std::string(key)); }
    inline RegEntry& get_entry(RegistryUint key) { return *entries_uint.at(key); }
    inline const RegEntry& get_entry(RegistryUint key) const { return *entries_uint.at(key); }

    /// @brief Gets the index for an entry, or \ref RegistryNull if it does not exist.
    RegistryUint get_index(std::string_view key) const;

    /// @brief Checks whether an entry name is registered (or queued to be registered).
    virtual bool has_registry(std::string_view key);

    /// @brief Adds (or queues) an entry to this registry.
    virtual void add_registry(std::string&& name, RegEntryFactory&& factory, double priority = 1);

    /// @brief Removes (or unqueues) an entry from this registry.
    virtual void remove_registry(std::string&& name);

    std::unordered_map<RegistryUint, std::shared_ptr<RegEntry>> entries_uint{};
    std::unordered_map<std::string, std::shared_ptr<RegEntry>> entries_name{};
    boost::bimap<std::string, RegistryUint> id_map{};

    static void register_entry(std::string_view registry_name, std::string_view regentry_name,
        RegEntryFactory entry_factory, double priority = 0.0);
};

struct RegistryList : triolib::BaseClass {
    tImplClass(RegistryList, triolib::BaseClass);

    /// @brief Reserved indices, keyed by registry identifier (e.g `minecraft:block`).
    std::map<std::string, boost::bimap<std::string, RegistryUint>> reservations{};

    virtual Registry& operator[](const std::string& registry_name) = 0;

    inline Registry& get_registry(std::string_view registry_name) { return (*this)[std::string(registry_name)]; }
};

#define registryClass(_regid)                                \
    static std::string static_get_regid() { return _regid; } \
    std::string get_regid() const override { return _regid; }

#define REGISTRY(classname) REGISTER_CLASS(classname, parent<RegistryList>)

/// @brief Registers a registry entry that is constructed with its name and index.
#define RESENTRY(classname, __resid, __regid)                                                                    \
    ;                                                                                                            \
    run_before_main {                                                                                            \
        ::Registry::register_entry(                                                                              \
            __regid, __resid, [](std::string&& entry_name, RegistryUint entry_id) -> std::shared_ptr<RegEntry> { \
                return std::make_shared<classname>(std::move(entry_name), entry_id);                             \
            });                                                                                                  \
    }
