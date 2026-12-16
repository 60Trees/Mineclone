/**
 * @author 60Trees_ (github.com/60Trees)
 * @version 1.0.0
 */

#include <triolib.hpp>
#include <exception>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef __EMSCRIPTEN__
#    include <emscripten.h>
#endif

#include <cmrc/cmrc.hpp>
CMRC_DECLARE(assets);

extern "C" const char* mc_client_location();

std::string_view load_asset(const std::string& path) {
    static auto fs = cmrc::assets::get_filesystem();
    auto file = fs.open(path);
    return {file.begin(), file.size()};
}

bool before_main = true;
std::vector<std::string> args = {};
std::vector<std::function<void()>> run_on_main = {};

int main(int argc, char** argv) {
    [[assume(1 + 1 == 2)]];  // for fun (:
    before_main = false;
    for (auto& func : run_on_main) func();

    args = std::vector<std::string>(argv + 1, argv + argc);

    std::string app_to_run = "Mineclone";

    if (!args.empty()) {
        if (args[0] == "--version") {
            console.log << "Mineclone version: 1.0.0";
            return 0;
        }
        std::string printval = "Args: ";
        for (size_t i = 0; i < args.size(); i++) {
            printval += "\n" + args[i];
            if (args[i] == "--app" && args.size() > i + 1) {
                app_to_run = args[i + 1];
                printval += " (app to run):";
            }
        }
        console.log << printval;
    }

    using namespace triolib;

    auto main_err = console.title(RED "  MAIN", console.err);
    auto main_out = console.title(GREEN "  MAIN", console.log);

    BaseClassPtr app = nullptr;
    bool failed = false;

    // Logs the error, runs the app's error function, then discards the app.
    // If the error function throws, that is logged too. Either way we carry on towards `return 0`.
    auto on_error = [&](const std::exception& e, char stage, const char* what) {
        main_err << "Error " << get_dynamic_name(e) << " while " << what << ":\n" << e.what();
        failed = true;
        if (!app) return;  // nothing was constructed, so there is nothing to clean up

        try {
            app->error_cleanup(e, stage);
        } catch (const std::exception& e2) {
            main_err << "Error " << get_dynamic_name(e2) << " while running error_cleanup:\n" << e2.what();
        } catch (...) {
            main_err << "Unknown error while running error_cleanup";
        }
        app.reset();
    };

    // Runs `fn`. Returns false if it threw (after on_error has handled it).
    auto guarded = [&](char stage, const char* what, auto&& fn) -> bool {
        try {
            fn();
            return true;
        } catch (const std::exception& e) {
            on_error(e, stage, what);
        } catch (...) {
            on_error(std::runtime_error("non-standard exception"), stage, what);
        }
        return false;
    };

    // `i`nit, `l`oop and `q`uit match the stage chars documented on error_cleanup.
    // Construction has no stage char, and when it fails there is no object to clean up anyway.
    main_out << "Constructing";
    if (!guarded('i', "constructing", [&] { app = construct_class(app_to_run); })) return 0;

    main_out << "Initializing";
    if (!guarded('i', "initializing", [&] { app->init(); })) return 0;

    main_out << "Looping";

    // One iteration. Returns false when the loop should stop (done, or it threw).
    auto step = [&]() -> bool {
        if (app->done) return false;
        return guarded('l', "looping", [&] { app->loop(); });
    };

    auto finish = [&] {
        if (!failed) {
            main_out << "Quitting";
            guarded('q', "quitting", [&] { app->quit(); });
        }
        if (app) {
            main_out << "Deconstructing";
            app.reset();
        }
        main_out << (failed ? "Goodbye ):" : "Goodbye (:");
    };

#ifdef __EMSCRIPTEN__
    // simulate_infinite_loop = 1 means main never returns, so shutdown has to happen inside the callback.
    static std::function<void()> tick;
    tick = [&] {
        if (step()) return;
        emscripten_cancel_main_loop();
        finish();
        emscripten_force_exit(0);
    };
    emscripten_set_main_loop_arg([](void* userdata) { (*static_cast<std::function<void()>*>(userdata))(); }, &tick,
        0 /* let the browser drive fps via rAF */, 1 /* simulate infinite loop */);
    return 0;  // not reached
#else
    while (step()) {
    }
    finish();
    return 0;
#endif
}
