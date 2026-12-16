#pragma once

#include <world/server/main.hpp>

struct WorldEditorProvider : triolib::BaseClass {
    tImplClass(WorldEditorProvider, triolib::BaseClass);
    virtual WorldEditor& get_world_editor() = 0;
};
