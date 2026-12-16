#include "registry.hpp"

namespace {
    struct FactoryEntry {
        RegEntryFactory factory;
        double priority;
    };

    using FactoryMap = std::unordered_map<std::string, std::unordered_map<std::string, FactoryEntry>>;

    /// @brief Function-local so that entries registered during static initialization
    /// can safely register before this translation unit's dynamic initialization runs.
    FactoryMap& registry_entry_factories() {
        static FactoryMap value;
        return value;
    }

    std::shared_ptr<RegEntry> make_entry(const std::string& entry_name, RegistryUint id, RegEntryFactory factory) {
        if (!factory) throw std::runtime_error("Registry factory is null for entry: " + entry_name);
        auto entry = factory(std::string(entry_name), id);
        if (!entry) throw std::runtime_error("Registry factory returned null for entry: " + entry_name);
        return entry;
    }
}  // namespace

void Registry::init() {
    name = get_regid();
    enable(reservations);
}

void Registry::quit() { disable(); }

void Registry::disable() {
    entries_name.clear();
    entries_uint.clear();
    id_map.clear();
    enabled = false;
}

RegistryUint Registry::get_id(
    const std::string& entry_name, const boost::bimap<std::string, RegistryUint>& reservations) const {
    if (reservations.left.count(entry_name) > 0) return reservations.left.at(entry_name);
    if (id_map.left.count(entry_name) > 0) return id_map.left.at(entry_name);

    for (RegistryUint retval = RegistryBegin; retval < RegistryNull; ++retval) {
        if (id_map.right.count(retval) > 0) continue;
        if (reservations.right.count(retval) > 0) continue;
        return retval;
    }

    return RegistryNull;
}

void Registry::enable(const boost::bimap<std::string, RegistryUint>& reservations) {
    if (name.empty()) name = get_regid();
    disable();
    this->reservations = reservations;

    const auto factories = registry_entry_factories().find(name);
    if (factories != registry_entry_factories().end()) {
        for (const auto& [entry_name, factory] : factories->second) {
            const RegistryUint id = get_id(entry_name, reservations);
            if (id == RegistryNull)
                throw std::runtime_error("Registry " + name + " is full; cannot register entry: " + entry_name);

            auto entry = make_entry(entry_name, id, factory.factory);
            id_map.insert({entry_name, id});
            entries_name[entry_name] = entry;
            entries_uint[id] = entry;
        }
    }

    enabled = true;
}

void Registry::register_entry(
    std::string_view registry_name, std::string_view regentry_name, RegEntryFactory entry_factory, double priority) {
    tassert(before_main);
    tassert(entry_factory != nullptr);

    auto& regmap = registry_entry_factories()[std::string(registry_name)];
    const auto existing = regmap.find(std::string(regentry_name));
    if (existing != regmap.end() && existing->second.priority > priority) return;

    regmap[std::string(regentry_name)] = {entry_factory, priority};
}

bool Registry::has_registry(std::string_view key) {
    if (name.empty()) name = get_regid();
    const auto factories = registry_entry_factories().find(name);
    return factories != registry_entry_factories().end() && factories->second.contains(std::string(key));
}

void Registry::add_registry(std::string&& entry_name, RegEntryFactory&& factory, double priority) {
    tassert(factory != nullptr);
    if (name.empty()) name = get_regid();

    auto& regmap = registry_entry_factories()[name];
    const auto existing_factory = regmap.find(entry_name);
    if (existing_factory != regmap.end() && existing_factory->second.priority > priority) return;
    regmap[entry_name] = {factory, priority};

    if (!enabled) return;

    if (const auto existing = entries_name.find(entry_name); existing != entries_name.end()) {
        id_map.right.erase(existing->second->id);
        entries_uint.erase(existing->second->id);
        entries_name.erase(existing);
    }

    const RegistryUint id = get_id(entry_name, reservations);
    if (id == RegistryNull) throw std::runtime_error("Registry " + name + " is full; cannot add entry: " + entry_name);

    auto entry = make_entry(entry_name, id, factory);
    id_map.insert({entry_name, id});
    entries_name[entry_name] = entry;
    entries_uint[id] = entry;
}

void Registry::remove_registry(std::string&& entry_name) {
    if (name.empty()) name = get_regid();
    if (const auto factories = registry_entry_factories().find(name); factories != registry_entry_factories().end())
        factories->second.erase(entry_name);

    const auto existing = entries_name.find(entry_name);
    if (existing == entries_name.end()) return;

    id_map.right.erase(existing->second->id);
    entries_uint.erase(existing->second->id);
    entries_name.erase(existing);
}

RegistryUint Registry::get_index(std::string_view key) const {
    const auto existing = entries_name.find(std::string(key));
    return existing == entries_name.end() ? RegistryNull : existing->second->id;
}

/// The registries are the mods of this subapp.
struct RegistryListImpl : RegistryList {
    tImplClass(RegistryListImpl, RegistryList);

    void init() override {
        for (auto& [_, child] : classes) {
            auto* registry = dynamic_cast<Registry*>(child.get());
            if (!registry) continue;

            registry->name = registry->get_regid();
            const auto reserved = reservations.find(registry->name);
            registry->reservations =
                reserved == reservations.end() ? boost::bimap<std::string, RegistryUint>{} : reserved->second;
        }

        BaseClass::init();
    }

    void quit() override { BaseClass::quit(); }

    Registry& operator[](const std::string& registry_name) override {
        for (auto& [_, child] : classes) {
            auto* registry = dynamic_cast<Registry*>(child.get());
            if (!registry) continue;
            if (registry->name == registry_name || registry->get_regid() == registry_name) return *registry;
        }

        throw std::out_of_range("Registry does not exist: " + registry_name);
    }
} REGISTER_CLASS(RegistryListImpl, impl<RegistryList>);
