#include <triolib.hpp>
#include <algorithm>
#include <set>
#include <vector>

namespace triolib {
    // <AI>
    namespace {
        using OrderFn = bool (BaseClass::*)(const BaseClass*) const;
        using PriorityFn = double (BaseClass::*)() const;

        /// Computes an order for `nodes` using the given before/after predicates.
        /// Disagreements between two classes are settled by priority (higher wins); equal priority is an error.
        /// Anything that is in conflict is added to `removed` and left out of the result.
        std::vector<BaseClass*> compute_order(const std::vector<BaseClass*>& nodes, OrderFn before, OrderFn after,
            PriorityFn priority, std::set<BaseClass*>& removed, Console& console, const char* stage) {
            const size_t n = nodes.size();

            // Query every ordered pair exactly once.
            std::vector<std::vector<char>> bf(n, std::vector<char>(n, 0)), af(n, std::vector<char>(n, 0));
            std::vector<double> prio(n);
            for (size_t i = 0; i < n; i++) {
                prio[i] = (nodes[i]->*priority)();
                for (size_t j = 0; j < n; j++) {
                    if (i == j) continue;
                    bf[i][j] = (nodes[i]->*before)(nodes[j]);
                    af[i][j] = (nodes[i]->*after)(nodes[j]);
                }
            }

            std::vector<char> dead(n, 0);
            auto kill = [&](size_t i, size_t other, const char* why) {
                console.err << stage << " order: " << nodes[i]->vname() << " removed (" << why << " "
                            << nodes[other]->vname() << ")";
                dead[i] = 1;
            };

            // A class contradicting itself can't be fixed by priority, since priority only settles
            // disagreements between two classes.
            for (size_t i = 0; i < n; i++)
                for (size_t j = 0; j < n; j++)
                    if (i != j && bf[i][j] && af[i][j]) {
                        kill(i, j, "says it goes both before and after");
                        break;
                    }

            // Snapshot, so pairwise removals below don't change which pairs get examined.
            const std::vector<char> self_dead = dead;

            // Both claim the same direction: higher priority keeps its claim, the other claim is dropped.
            // `ci` / `cj` are i's and j's claims about each other.
            auto resolve = [&](size_t i, size_t j, char& ci, char& cj, const char* what) {
                if (prio[i] == prio[j]) {
                    kill(i, j, what);
                    kill(j, i, what);
                    return;
                }
                const bool i_wins = prio[i] > prio[j];
                (i_wins ? cj : ci) = 0;
                const size_t w = i_wins ? i : j, l = i_wins ? j : i;
                console.warn << stage << " order: " << nodes[w]->vname() << " and " << nodes[l]->vname()
                             << " both want to go " << what << " each other; " << nodes[w]->vname()
                             << " wins on priority";
            };

            for (size_t i = 0; i < n; i++)
                for (size_t j = i + 1; j < n; j++) {
                    if (self_dead[i] || self_dead[j]) continue;
                    if (bf[i][j] && bf[j][i]) resolve(i, j, bf[i][j], bf[j][i], "before");
                    if (af[i][j] && af[j][i]) resolve(i, j, af[i][j], af[j][i], "after");
                }

            // "i goes first relative to j". For survivors this can never be true in both
            // directions, because every such case was resolved or removed above.
            auto first = [&](size_t i, size_t j) { return bf[i][j] || af[j][i]; };

            // Topological sort (Kahn). Ties break by index, i.e. by name, so the order is deterministic.
            // If a longer cycle (A < B < C < A) is found, the nodes involved are removed and we retry.
            std::vector<size_t> result;
            while (true) {
                std::vector<std::vector<size_t>> adj(n);
                std::vector<size_t> indeg(n, 0);
                for (size_t i = 0; i < n; i++)
                    for (size_t j = 0; j < n; j++)
                        if (i != j && !dead[i] && !dead[j] && first(i, j)) {
                            adj[i].push_back(j);
                            indeg[j]++;
                        }

                std::set<size_t> ready;
                size_t alive = 0;
                for (size_t i = 0; i < n; i++)
                    if (!dead[i]) {
                        alive++;
                        if (indeg[i] == 0) ready.insert(i);
                    }

                result.clear();
                while (!ready.empty()) {
                    size_t u = *ready.begin();
                    ready.erase(ready.begin());
                    result.push_back(u);
                    for (size_t v : adj[u])
                        if (--indeg[v] == 0) ready.insert(v);
                }
                if (result.size() == alive) break;

                // Leftovers are on a cycle or downstream of one. Strip the downstream ones
                // (no edges into the leftover set) so only the cycle itself is blamed.
                std::set<size_t> left;
                for (size_t i = 0; i < n; i++)
                    if (!dead[i] && indeg[i] > 0) left.insert(i);
                for (bool changed = true; changed;) {
                    changed = false;
                    for (auto it = left.begin(); it != left.end();) {
                        bool has_out =
                            std::any_of(adj[*it].begin(), adj[*it].end(), [&](size_t v) { return left.contains(v); });
                        if (!has_out) {
                            it = left.erase(it);
                            changed = true;
                        } else
                            ++it;
                    }
                }
                for (size_t i : left) {
                    console.err << stage << " order: " << nodes[i]->vname() << " removed (part of an ordering cycle)";
                    dead[i] = 1;
                }
            }

            std::vector<BaseClass*> out;
            out.reserve(result.size());
            for (size_t i : result) out.push_back(nodes[i]);
            for (size_t i = 0; i < n; i++)
                if (dead[i]) removed.insert(nodes[i]);
            return out;
        }
    }  // namespace

    void BaseClass::constructor() {
        classes = construct_children_for(vname());

        std::vector<BaseClass*> nodes;
        for (auto& [name, ptr] : classes) nodes.push_back(ptr.get());

        auto drop = [&](const std::set<BaseClass*>& removed) {
            std::erase_if(classes, [&](const auto& kv) { return removed.contains(kv.second.get()); });
        };

        // Init is calculated first. Anything removed there is gone from `classes` entirely.
        std::set<BaseClass*> removed;
        init_order = compute_order(nodes, &BaseClass::order_init_goes_before, &BaseClass::order_init_goes_after,
            &BaseClass::order_init_priority, removed, console, "init");
        drop(removed);

        // Loop is calculated on the survivors.
        nodes.erase(
            std::remove_if(nodes.begin(), nodes.end(), [&](BaseClass* c) { return removed.contains(c); }), nodes.end());
        std::set<BaseClass*> removed_loop;
        loop_order = compute_order(nodes, &BaseClass::order_loop_goes_before, &BaseClass::order_loop_goes_after,
            &BaseClass::order_loop_priority, removed_loop, console, "loop");
        drop(removed_loop);

        // A class removed during the loop pass must not stay in init_order.
        std::erase_if(init_order, [&](BaseClass* c) { return removed_loop.contains(c); });

        // Quit order is just std::views::reverse(init_order).
    }
    // </AI>
}  // namespace triolib

void triolib::BaseClass::init() {
    if (init_order.empty()) return;
    std::set<std::string> names_to_remove;
    for (auto* child : init_order) {
        if (!child) continue;
        try {
            child->init();
        } catch (const std::exception& e) {
            console.err << "Exception " << get_dynamic_name(e) << "thrown from " << child->vname() << "::init():\n"
                        << e.what();
            names_to_remove.insert(child->vname());
            child = nullptr;
        }
    }
    if (!names_to_remove.empty()) {
        for (const auto& name : names_to_remove) remove_child(name);
        names_to_remove.clear();
    }
}
void triolib::BaseClass::loop() {
    if (loop_order.empty()) return;
    std::set<std::string> names_to_remove;
    for (auto* child : loop_order) {
        if (!child) continue;
        if (child->done) {
            names_to_remove.insert(child->vname());
            child = nullptr;
            continue;
        }
        try {
            child->loop();
        } catch (const std::exception& e) {
            console.err << "Exception " << get_dynamic_name(e) << "thrown from " << child->vname() << "::loop():\n"
                        << e.what();
            names_to_remove.insert(child->vname());
            child = nullptr;
        }
    }
    if (!names_to_remove.empty()) {
        for (const auto& name : names_to_remove) remove_child(name);
        names_to_remove.clear();
    }
}
void triolib::BaseClass::quit() {
    if (init_order.empty()) return;
    std::set<std::string> names_to_remove;
    for (int i = init_order.size(); i >= 0; i--) {
        auto* child = init_order[i];
        if (!child) continue;
        try {
            child->init();
        } catch (const std::exception& e) {
            console.err << "Exception " << get_dynamic_name(e) << "thrown from " << child->vname() << "::init():\n"
                        << e.what();
            names_to_remove.insert(child->vname());
            child = nullptr;
        }
    }
    if (!names_to_remove.empty()) {
        for (const auto& name : names_to_remove) remove_child(name);
        names_to_remove.clear();
    }
}

void triolib::BaseClass::remove_child(std::string_view name) {
    const auto predicate = [&](BaseClass* c) { return c->vname() == name; };
    std::erase_if(init_order, predicate);
    std::erase_if(loop_order, predicate);
    classes.erase(name.data());
}

triolib::BaseClass& triolib::BaseClass::load(std::string_view name) {
    if (name == vname()) throw std::logic_error("What are you doing?! You can't just load yourself, " + vname() + "!");
    if (classes.contains(name.data())) return *classes.at(name.data());
    BaseClassRegistrar* best = nullptr;
    for (auto& [__, registrar] : class_registry) {
        if (registrar.impl_name != name) continue;
        if (registrar.constructor_priority > best->constructor_priority) best = &registrar;
    }
    if (!best)
        throw std::out_of_range("Out of " + std::to_string(class_registry.size()) + " registered classes, " + vname() +
                                " could not find the class " + std::string(name) + ". What a shame");

    // shared pointer
    BaseClassPtr ptr = best->constructor(this, console);

    if (!ptr)
        throw bad_registrar("Registrar for " + std::string(name) + " returned nullptr in " + vname() +
                            ". Probably a developer skill issue");
    classes[name.data()] = ptr;
    return *ptr;
}

namespace triolib {
    std::map<std::string, BaseClassRegistrar> class_registry;
    std::map<std::string, std::vector<std::string>> parent_children_map;
    // <AI>

    namespace {
        void do_register(std::string_view name, BaseClassConstructor constructor, std::string_view impl_name,
            std::string_view parent_name, double priority) {
            if (name.empty()) throw bad_registrar("Cannot register a class with an empty name");
            if (!constructor) throw bad_registrar("Class " + std::string(name) + " registered without a constructor");
            if (name == parent_name)
                throw bad_registrar(
                    "Class " + std::string(name) + " cannot be its own parent. That's a little messed up");

            // operator[] default-constructs the entry if it is missing. If a child registered first, this
            // entry may already exist as a placeholder holding `children`, so fill in fields rather than replace.
            BaseClassRegistrar& self = class_registry[std::string(name)];

            if (self.constructor) throw bad_registrar("Class " + std::string(name) + " was registered twice");

            self.impl_name = impl_name;
            self.constructor = std::move(constructor);
            self.constructor_priority = priority;

            if (parent_children_map.contains(impl_name.data())) {
                for (auto& child_name : parent_children_map.at(name.data())) {
                    self.children.push_back(&class_registry.at(child_name));
                }
            }

            if (!parent_name.empty()) {
                if (!parent_children_map.contains(parent_name.data())) parent_children_map[parent_name.data()] = {};
                parent_children_map.at(parent_name.data()).push_back(name.data());

                for (auto& [_, registrar] : class_registry)
                    if (!registrar.impl_name.empty() && registrar.impl_name == parent_name)
                        registrar.children.push_back(&self);
            }
        }
    }  // namespace

    void register_class(std::string_view name, BaseClassConstructor constructor, std::string_view parent_name) {
        do_register(name, std::move(constructor), "", parent_name, 0.0);
    }

    void register_class_impl(std::string_view name, BaseClassConstructor constructor, std::string_view impl_name,
        std::string_view parent_name, double priority) {
        if (impl_name.empty())
            throw bad_registrar("Class " + std::string(name) + ": register_class_impl needs a non-empty impl_name");
        do_register(name, std::move(constructor), impl_name, parent_name, priority);
    }
    // </AI>
}  // namespace triolib

static constexpr std::string_view newline = "\n";
static constexpr std::string_view midnewl = GREY " │ " RESET;
static constexpr std::string_view endnewl = GREY " └ " RESET;

#define __mkpref(coloured_text)                                                           \
    logger::string_function {                                                             \
        [] { return std::string(GREY) + TIMESTAMP + " " RESET coloured_text RESET ": "; } \
    }

Console console{
    .enabled = true,

    .log = {logger::string_source{__mkpref("   LOG")}, logger::string_source{std::string{newline}}, true, false,
        logger::string_source{std::string{midnewl}}, logger::string_source{std::string{endnewl}}, std::cout},

    .info = {logger::string_source{__mkpref(ITALIC "  INFO")}, logger::string_source{std::string{newline}}, true, false,
        logger::string_source{std::string{midnewl}}, logger::string_source{std::string{endnewl}}, std::cout},

    .warn = {logger::string_source{__mkpref(YELLOW "  WARN")}, logger::string_source{std::string{newline}}, true, false,
        logger::string_source{std::string{midnewl}}, logger::string_source{std::string{endnewl}}, std::cerr},

    .err = {logger::string_source{__mkpref(RED " ERROR")}, logger::string_source{std::string{newline}}, true, false,
        logger::string_source{std::string{midnewl}}, logger::string_source{std::string{endnewl}}, std::cerr},

    .debug = {logger::string_source{__mkpref(GREEN DIM ITALIC " DEBUG")}, logger::string_source{std::string{newline}},
        true, false, logger::string_source{std::string{midnewl}}, logger::string_source{std::string{endnewl}},
        std::cout},
};

logger::Logger Console::generate_from_ostream(std::ostream& ostream) {
    return {logger::string_source{__mkpref("NULL_LOGGER")}, logger::string_source{std::string{newline}}, true, false,
        logger::string_source{std::string{midnewl}}, logger::string_source{std::string{endnewl}}, ostream};
}

logger::Logger Console::title(std::string_view _title) { return title(_title, console.log); }
logger::Logger Console::title(std::string_view _title, const logger::Logger& extends_off) {
    logger::Logger retval = extends_off;

    const std::string title = std::string(_title);
    retval.prefix =
        logger::string_function{[title] { return std::string(GREY) + TIMESTAMP + " " RESET + title + RESET + ": "; }};

    return retval;
}
