#include "main.hpp"

struct WorldEditorProviderImpl : WorldEditorProvider {
    tImplClass(WorldEditorProviderImpl, WorldEditorProvider);
    WorldEditor& get_world_editor() override {
        throw std::logic_error("WorldEditorProviderImpl::get_world_editor() not implemented");
    }

    void init() override {}
    void loop() override {}
    void quit() override {}
} REGISTER_CLASS(WorldEditorProviderImpl, impl<WorldEditorProvider>, parent<WorldServer>);
