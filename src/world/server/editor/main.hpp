#pragma once

#include <world/server/main.hpp>

struct WorldEditorProvider : triolib::Module {
    virtual WorldEditor& get_world_editor() = 0;
};
