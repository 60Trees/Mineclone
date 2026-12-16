#include <SDL3/SDL_scancode.h>
#include <base/controls.hpp>

struct ControlsImpl : virtual Controls {
    inline static std::string sname() noexcept {
        static std::string s = __PRETTY_FUNCTION__;
        constexpr size_t front = 19, back = 9;
        return s.substr(front, s.size() - front - back);
    }
    inline virtual std::string vname() const noexcept override {
        static std::string s = __PRETTY_FUNCTION__;
        constexpr size_t front = 20, back = 15;
        return s.substr(20, s.size() - front - back);
    }
    inline ControlsImpl(::triolib::BaseClass* parent, ::Console& console) : BaseClass(parent, console) {
        this->constructor();
    }

    void init() override {
        input_handler = parent->get<InputHandler>();

        controls["forward"] = std::make_unique<KbPushCtl>(*input_handler, SDL_SCANCODE_W);
        controls["backward"] = std::make_unique<KbPushCtl>(*input_handler, SDL_SCANCODE_S);
        controls["left"] = std::make_unique<KbPushCtl>(*input_handler, SDL_SCANCODE_A);
        controls["right"] = std::make_unique<KbPushCtl>(*input_handler, SDL_SCANCODE_D);
        controls["jump"] = std::make_unique<KbPushCtl>(*input_handler, SDL_SCANCODE_SPACE);
        controls["sneak"] = std::make_unique<KbPushCtl>(*input_handler, SDL_SCANCODE_LSHIFT);
        controls["sprint"] = std::make_unique<KbPushCtl>(*input_handler, SDL_SCANCODE_R);
        controls["look_up"] = std::make_unique<MousePushCtl>(*input_handler, MousePushCtl::UP);
        controls["look_down"] = std::make_unique<MousePushCtl>(*input_handler, MousePushCtl::DOWN);
        controls["look_left"] = std::make_unique<MousePushCtl>(*input_handler, MousePushCtl::LEFT);
        controls["look_right"] = std::make_unique<MousePushCtl>(*input_handler, MousePushCtl::RIGHT);

        controls["detach_camera"] = std::make_unique<KbToggleCtl>(*input_handler, SDL_SCANCODE_BACKSLASH, 1);
    }
    void loop() override {
        for (auto& [_, control] : controls) control->update();
    }
    void quit() override {}
} REGISTER_CLASS(ControlsImpl, parent<triolib::BaseApp>);
