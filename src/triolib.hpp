#pragma once

#include <map>
#include <memory>
#include <functional>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <logger.hpp>
#include <cxxabi.h>
#include <chrono>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>

extern struct Console {
    bool enabled;
    logger::Logger log, info, warn, err, debug;

    static logger::Logger title(std::string_view title, const logger::Logger& extends_off);
    static logger::Logger title(std::string_view title);
    static logger::Logger generate_from_ostream(std::ostream& ostream);
} console;

extern bool before_main;
extern std::vector<std::string> args;
extern std::vector<std::function<void()>> run_on_main;
std::string_view load_asset(const std::string& path);

enum BuildType : unsigned char {
    Debug = BUILD_TYPE_DEBUG,
    RelWithDebInfo = BUILD_TYPE_RELWITHDEBINFO,
    MinSizeRel = BUILD_TYPE_MINSIZEREL,
    Release = BUILD_TYPE_RELEASE,
};
constexpr static BuildType build_type = static_cast<BuildType>(BUILD_TYPE);
#define debug_only if constexpr (::build_type == ::Debug)

#define __tClass                                                 \
    /**                                                          \
     * Static name                                               \
     */                                                          \
    inline static std::string sname() noexcept {                 \
        static std::string s = __PRETTY_FUNCTION__;              \
        constexpr size_t front = 19, back = 9;                   \
        return s.substr(front, s.size() - front - back);         \
    }                                                            \
    /**                                                          \
     * Virtual name                                              \
     */                                                          \
    inline virtual std::string vname() const noexcept override { \
        static std::string s = __PRETTY_FUNCTION__;              \
        constexpr size_t front = 20, back = 15;                  \
        return s.substr(20, s.size() - front - back);            \
    }

#define tImplClass(className, parentName)                                                  \
    __tClass;                                                                              \
    inline className(BaseClass* parent, Console& console, bool default_constructor = true) \
        : parentName(parent, console, false) {                                             \
        if (default_constructor) className::constructor();                                 \
    }
#define tImplClassConstructor(className, parentName, hasDefaultConstructor)                                 \
    __tClass;                                                                                               \
    inline className(BaseClass* parent, Console& console, bool default_constructor = hasDefaultConstructor) \
        : parentName(parent, console, false) {                                                              \
        if (default_constructor) className::constructor();                                                  \
    }                                                                                                       \
    void constructor() /* Continue after macro, e.g `tImplClassConstructor(...) { ... }` */

namespace triolib {
    template <typename T>
    inline std::string get_dynamic_name(const T& e) {
        const char* name = typeid(e).name();

#if defined(__GNUC__) || defined(__clang__)
        int status = 0;
        char* demangled = abi::__cxa_demangle(name, nullptr, nullptr, &status);

        if (status == 0 && demangled) {
            std::string result(demangled);
            std::free(demangled);
            return result;
        }
#endif

        return name;
    }

    template <typename T>
    inline std::string get_dynamic_name(const T* e) {
        return get_dynamic_name(*e);
    }

    struct BaseClass;

    using BaseClassPtr = std::shared_ptr<BaseClass>;

    std::map<std::string, BaseClassPtr> construct_children_for(BaseClass& parent);
    BaseClassPtr construct_class(std::string_view class_name);
    Console& get_console(std::string_view class_name);

    using BaseClassConstructor = std::function<BaseClassPtr(BaseClass*, Console&)>;

    /// @brief Registers a class with the Triolib system.
    /// @param parent If the class has a parent, then every time the parent is constructed, the child will
    /// be constructed as well. If the parent is not specified, then it will have to be manually loaded,
    /// initialized, looped and quit.
    /// @note Must be called before the main class is constructed
    struct BaseClassRegistrar {
        /// @brief The concrete name of the class that was registered.
        std::string name;
        /// @brief The name of the class it implements.
        /// Usually, an abstract class (e.g DebugScreen) will have multiple implementations (e.g
        /// DebugScreenImpl1, DebugScreenImpl2) that all have the same impl_name, DebugScreen. This is so
        /// that other code can ask for a DebugScreen and get one, regardless of which implementation is
        /// used.
        /// @note Can be blank to mean that it is a standalone class that is not an implementation of any
        /// other class.
        std::string impl_name;
        /// @brief The human readable name of the class it rides on (empty if it has no parent).
        std::string parent_name;
        /// @brief Returns true if the given object is the kind of parent this class rides on.
        /// @note Empty means this class does not ride on any parent and must be loaded manually.
        std::function<bool(const BaseClass&)> parent_matches;
        BaseClassConstructor constructor;
        double constructor_priority = 0.0;
        std::vector<BaseClassRegistrar*> children;
    };


    void register_class(std::string_view name, BaseClassConstructor constructor, std::string_view parent_name = "",
        std::function<bool(const BaseClass&)> parent_matches = {});
    void register_class_impl(std::string_view name, BaseClassConstructor constructor, std::string_view impl_name,
        std::string_view parent_name = "", double priority = 1.0,
        std::function<bool(const BaseClass&)> parent_matches = {});

    // <AI>
    namespace opts {
        template <typename T>
        struct Parent {};
        template <typename T>
        struct Impl {};
        struct Priority {
            double value;
        };

        template <typename T>
        inline constexpr Parent<T> parent{};
        template <typename T>
        inline constexpr Impl<T> impl{};
        inline constexpr Priority priority(double v) { return {v}; }
    }  // namespace opts

    namespace detail {
        struct RegisterOptions {
            std::string parent;
            std::string impl;
            double priority = 1.0;
            std::function<bool(const BaseClass&)> parent_matches;
        };

        template <typename T>
        void apply_option(RegisterOptions& o, opts::Parent<T>) {
            o.parent = T::sname();
            o.parent_matches = [](const BaseClass& candidate) {
                return dynamic_cast<const T*>(&candidate) != nullptr;
            };
        }
        template <typename T>
        void apply_option(RegisterOptions& o, opts::Impl<T>) {
            o.impl = T::sname();
        }
        inline void apply_option(RegisterOptions& o, opts::Priority p) { o.priority = p.value; }

        template <typename T>
        inline constexpr bool is_parent_v = false;
        template <typename T>
        inline constexpr bool is_parent_v<opts::Parent<T>> = true;
        template <typename T>
        inline constexpr bool is_impl_v = false;
        template <typename T>
        inline constexpr bool is_impl_v<opts::Impl<T>> = true;
        template <typename T>
        inline constexpr bool is_priority_v = std::is_same_v<T, opts::Priority>;
    }  // namespace detail

    template <typename T, typename... Opts>
    void register_class_with(Opts... opts) {
        constexpr int parents = (0 + ... + detail::is_parent_v<Opts>);
        constexpr int impls = (0 + ... + detail::is_impl_v<Opts>);
        constexpr int priorities = (0 + ... + detail::is_priority_v<Opts>);

        static_assert(parents + impls > 0,
            "REGISTER_CLASS needs impl<...>, parent<...>, or both. "
            "A class that does neither is a main class: use REGISTER_APP instead.");
        static_assert(parents <= 1, "REGISTER_CLASS: at most one parent<...>");
        static_assert(impls <= 1, "REGISTER_CLASS: at most one impl<...>");
        static_assert(priorities <= 1, "REGISTER_CLASS: at most one priority(...)");
        static_assert(priorities == 0 || impls == 1, "REGISTER_CLASS: priority(...) only applies to impl<...>");

        detail::RegisterOptions o;
        (detail::apply_option(o, opts), ...);

        BaseClassConstructor ctor = [](BaseClass* p, Console& c) -> BaseClassPtr { return std::make_shared<T>(p, c); };

        if (impls == 0)
            register_class(T::sname(), ctor, o.parent, o.parent_matches);  // riding a parent only
        else
            register_class_impl(T::sname(), ctor, o.impl, o.parent, o.priority, o.parent_matches);
    }

#define REGISTER_CLASS(classname, ...)                          \
    ;                                                           \
    run_before_main {                                           \
        using namespace ::triolib::opts;                        \
        ::triolib::register_class_with<classname>(__VA_ARGS__); \
    }
    namespace detail {
        template <typename T>
        BaseClassConstructor make_constructor() {
            static_assert(std::is_base_of_v<BaseClass, T>, "Registered classes must derive from triolib::BaseClass");
            static_assert(std::is_constructible_v<T, BaseClass*, Console&>,
                "Registered classes need a constructor taking (BaseClass* parent, Console& console)");
            return [](BaseClass* p, Console& c) -> BaseClassPtr { return std::make_shared<T>(p, c); };
        }
    }  // namespace detail

    /// Registers a main class: not an implementation of anything and not riding a parent.
    /// It is never constructed automatically; whoever owns it calls construct_class(T::sname())
    /// and drives init / loop / quit by hand.
    template <typename T>
    void register_main() {
        register_class(T::sname(), detail::make_constructor<T>());
    }

#define REGISTER_APP(classname) \
    ;                           \
    run_before_main { ::triolib::register_main<classname>(); }
    // </AI>

    struct bad_registrar : public std::logic_error {
        using std::logic_error::logic_error;
    };

    /**
     * @brief The central, base Triolib class.
     */
    class BaseClass {
        // TODO: Spam shared_mutexes everywhere. Too lazy to do it myself.
        public:
        virtual ~BaseClass();
        virtual std::string vname() const noexcept = 0;

        inline BaseClass(BaseClass* parent, Console& console, bool default_constructor = true)
            : parent(parent), console(console), application(parent ? parent->application : this) {
            if (default_constructor) BaseClass::constructor();
        }

        /// @brief The parent of this class.
        BaseClass* parent;
        Console& console;
        /// @brief The root class of the tree (the app).
        BaseClass* application = nullptr;

        /// @brief Runs on construction
        void constructor();

        template <typename T>
        inline T& as() {
            return dynamic_cast<T&>(*this);
        }
        inline BaseClass& get(std::string_view name) {
            const std::string key{name};
            if (classes.contains(key)) return *classes.at(key);
            throw std::out_of_range("No class with name " + key + " found in " + vname() + ". ): ");
        }
        template <typename T>
        inline T& get(std::string_view name = T::sname()) {
            const std::string key{name};
            if (auto it = classes.find(key); it != classes.end()) return dynamic_cast<T&>(*it->second);
            for (auto& [_, child] : classes)
                if (auto* result = dynamic_cast<T*>(child.get())) return *result;
            throw std::out_of_range("No class of type " + key + " found in " + vname() + ". ): ");
        }
        /// @brief Finds a child class, returning nullptr if it does not exist or is the wrong type.
        template <typename T>
        inline T* find(std::string_view name = T::sname()) {
            if (auto it = classes.find(std::string{name}); it != classes.end())
                return dynamic_cast<T*>(it->second.get());
            for (auto& [_, child] : classes)
                if (auto* result = dynamic_cast<T*>(child.get())) return result;
            return nullptr;
        }
        /// @brief Gets every child class that is of type T.
        template <typename T>
        inline std::vector<T*> get_all() {
            std::vector<T*> result;
            for (auto& [_, child] : classes)
                if (auto* value = dynamic_cast<T*>(child.get())) result.push_back(value);
            return result;
        }

        virtual double order_priority() const { return 0.0; }
        virtual bool order_init_goes_before(const BaseClass*) const { return false; }
        virtual bool order_init_goes_after(const BaseClass*) const { return false; }
        virtual double order_init_priority() const { return order_priority(); }
        virtual bool order_loop_goes_before(const BaseClass*) const { return false; }
        virtual bool order_loop_goes_after(const BaseClass*) const { return false; }
        virtual double order_loop_priority() const { return order_priority(); }

        /// @brief Initializes the class.
        virtual void init();
        /// @brief Loops the class.
        virtual void loop();
        /// @brief Quits the class.
        virtual void quit();

        bool done = false;

        /// @brief Called when an error is thrown during init / loop / quit.
        /// @param e The exception that was thrown.
        /// @param stage The stage in which the error was thrown. `'i'` for init, `'l'` for loop, `'q'` for
        /// quit.
        /// @note After called, this class will be removed from the class map and probably deconstructed
        /// (shared ptr).
        virtual void error_cleanup(const std::exception& e, char stage) noexcept {}

        std::map<std::string, BaseClassPtr> classes;

        /// @brief Loads a class by name into the `classes` map and initializes it.
        BaseClass& load(std::string_view name);
        template <typename T>
        inline T& load() {
            BaseClass* ptr = &load(T::sname());
            if (!ptr) throw std::runtime_error("Failed to load class " + T::sname() + " in " + vname());
            if (!dynamic_cast<T*>(ptr))
                throw bad_registrar(vname() + " failed to load class:\n" + ptr->vname() + " is not a " + T::sname() +
                                    ", even though it was registered as one. You should probably go fix that");
            return dynamic_cast<T&>(*ptr);
        }

        protected:
        /// @brief Removes a child class from the `classes` map and the internal ordering of the auto
        /// classes.
        void remove_child(BaseClass* child);

        inline void run_constructor() {
            if (constructed) return;
            this->constructor();
            constructed = true;
        }

        private:
        std::vector<BaseClass*> init_order;
        std::vector<BaseClass*> loop_order;
        bool constructed = false;
    };

    struct BaseApp : BaseClass {
        tImplClass(BaseApp, BaseClass);
    };

    namespace detail {
        struct RunBeforeMain {
            RunBeforeMain(void (*func)()) { func(); }
        };
        struct FuncAdd {
            friend void (*operator+(FuncAdd, void (*func)()))() { return func; }
        };
    }  // namespace detail
}  // namespace triolib

#define __concat(x, y) x##y
#define _concat(x, y) __concat(x, y)
#define run_before_main                                 \
    /**                                                 \
     * @brief Runs a function before the main function. \
     * @note DO NOT RUN IN A HEADER FILE.               \
     */                                                 \
    static ::triolib::detail::RunBeforeMain _concat(__RUN_BEFORE_MAIN, __COUNTER__) = ::triolib::detail::FuncAdd{} + []

#define tassert(to_check)                                                                \
    do {                                                                                 \
        if (!(to_check)) throw std::runtime_error("Assert `" #to_check "` has failed."); \
    } while (0)
#define tassertmsg(to_check, msg)                                                                            \
    do {                                                                                                     \
        if (!(to_check)) throw std::runtime_error("Assert `" #to_check "` has failed: " + std::string(msg)); \
    } while (0)
#define tasserterr(to_check, err)                                         \
    do {                                                                  \
        if (!(to_check)) throw err("Assert `" #to_check "` has failed."); \
    } while (0)
#define tassertmsgerr(to_check, msg, err)                                                     \
    do {                                                                                      \
        using namespace std;                                                                  \
        if (!(to_check)) throw err("Assert `" #to_check "` has failed: " + std::string(msg)); \
    } while (0)
#define tassertdo(to_check, action)                          \
    do {                                                     \
        if (!(to_check)) {                                   \
            {                                                \
                action;                                      \
            }                                                \
            throw err("Assert `" #to_check "` has failed."); \
        }                                                    \
    } while (0)
#define tassertdoerr(to_check, action, err)                  \
    do {                                                     \
        if (!(to_check)) {                                   \
            {                                                \
                action;                                      \
            }                                                \
            throw err("Assert `" #to_check "` has failed."); \
        }                                                    \
    } while (0)
#define tassertdomsg(to_check, action, msg)                                                     \
    do {                                                                                        \
        if (!(to_check)) {                                                                      \
            {                                                                                   \
                action;                                                                         \
            }                                                                                   \
            throw std::runtime_error("Assert `" #to_check "` has failed: " + std::string(msg)); \
        }                                                                                       \
    } while (0)
#define tassertdomsgerr(to_check, action, msg, err)                              \
    do {                                                                         \
        if (!(to_check)) {                                                       \
            {                                                                    \
                action;                                                          \
            }                                                                    \
            throw err("Assert `" #to_check "` has failed: " + std::string(msg)); \
        }                                                                        \
    } while (0)

#define twarnif(to_check)                                                    \
    do {                                                                     \
        if (!(to_check)) console.err << "Check `" #to_check "` has failed."; \
    } while (0)
#define twarnifmsg(to_check, msg)                                                    \
    do {                                                                             \
        if (!(to_check)) console.err << "Check `" #to_check "` has failed: " << msg; \
    } while (0)
#define twarniflogger(to_check, logger)                                              \
    do {                                                                             \
        if (!(to_check)) console.err << "Check `" #to_check "` has failed: " << log; \
    } while (0)
#define twarnifmsglogger(to_check, msg, logger)                                                     \
    do {                                                                                            \
        if (!(to_check)) console.err << "Check `" #to_check "` has failed: " << msg << ": " << log; \
    } while (0)
#define twarnifdo(to_check, action)                             \
    do {                                                        \
        if (!(to_check)) {                                      \
            console.err << "Check `" #to_check "` has failed."; \
            {                                                   \
                action;                                         \
            }                                                   \
        }                                                       \
    } while (0)
#define twarnifdoerr(to_check, action, err)                     \
    do {                                                        \
        if (!(to_check)) {                                      \
            console.err << "Check `" #to_check "` has failed."; \
            {                                                   \
                action;                                         \
            }                                                   \
            throw err("Check `" #to_check "` has failed.");     \
        }                                                       \
    } while (0)
#define twarnifdomsg(to_check, action, msg)                                                    \
    do {                                                                                       \
        if (!(to_check)) {                                                                     \
            console.err << "Check `" #to_check "` has failed: " << msg;                        \
            {                                                                                  \
                action;                                                                        \
            }                                                                                  \
            throw std::runtime_error("Check `" #to_check "` has failed: " + std::string(msg)); \
        }                                                                                      \
    } while (0)
#define twarnifdomsgerr(to_check, action, msg, err)                             \
    do {                                                                        \
        if (!(to_check)) {                                                      \
            console.err << "Check `" #to_check "` has failed: " << msg;         \
            {                                                                   \
                action;                                                         \
            }                                                                   \
            throw err("Check `" #to_check "` has failed: " + std::string(msg)); \
        }                                                                       \
    } while (0)

#if BUILD_TYPE <= BUILD_TYPE_RELWITHDEBINFO
#    define tassume(to_check, msg)     \
        do {                           \
            tassertmsg(to_check, msg); \
            [[assume(to_check)]];      \
        } while (0)
#else
#    define tassume(to_check, msg) [[assume(to_check)]]
#endif

/// Only runs if the code has ran less than `n` times.
#define run_times(n)                         \
    if ([] {                                 \
            static int _TRIOLIB_has_run = 0; \
            if (_TRIOLIB_has_run < n) {      \
                _TRIOLIB_has_run++;          \
                return true;                 \
            }                                \
            return false;                    \
        }())

/// Only runs if the code has not been run before.
#define run_once run_times(1)

/// Runs the code if the time since the last run is greater than `time` seconds.
#define run_limited(time)                                                                                           \
    if ([] {                                                                                                        \
            static auto _TRIOLIB_last_run = std::chrono::steady_clock::now() - std::chrono::duration<double>(time); \
            auto now = std::chrono::steady_clock::now();                                                            \
            if (now - _TRIOLIB_last_run > std::chrono::duration<double>(time)) {                                    \
                _TRIOLIB_last_run = now;                                                                            \
                return true;                                                                                        \
            }                                                                                                       \
            return false;                                                                                           \
        }())

#define __ /**                                                                                                      \
            * DO NOT USE IN HEADER FILES. EVER.                                                                     \
            * Rust-style no name discardable variables, e.g `int __ = 5;` will keep it in scope as if it's a normal \
            * variable. It is a random name, allowing you to do something like                                      \
            * `std::lock_guard __(some_mutex); std::lock_guard __(other_mutex);` without names clashing             \
            */                                                                                                      \
    _concat(_concat(_unique_name_, __COUNTER__), __LINE__)
