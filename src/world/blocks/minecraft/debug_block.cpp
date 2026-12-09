#include <world/blocks/main.hpp>
#include <world/blocks/templates/full_block.hpp>

namespace minecraft::Blocks {
    struct TestBlock : virtual Block, virtual FullBlock {
        std::string model = "minecraft:block/cobblestone";
        TestBlock() : FullBlock(true) { hardness = 1.5f; }
        blockDef(TestBlock);

        std::string get_blockstate() const override { return ""; }
        std::string get_block_model() const override {
            return ResourceHandler::format_identifier(model, "assets/{0}/models/{1}.json");
        }
    } RESENTRY(TestBlock, "mineclone:test_block", "minecraft:block");
}  // namespace minecraft::Blocks
