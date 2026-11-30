#include <world/blocks/main.hpp>
#include <world/blocks/templates/full_block.hpp>


namespace minecraft {
    struct test__Block : virtual Block, virtual Blocks::FullBlock<false> {
        std::string model = "minecraft:block/diamond_block";
        test__Block() { hardness = 1.5f; }
        blockDef(test__Block);

        std::string get_blockstate() const override { return ""; }
        std::string get_block_model() const override {
            return ResourceHandler::format_identifier(model, "assets/{0}/models/{1}.json");
        }
    } RESENTRY(test__Block, "mineclone:test_block", "minecraft:block");
}  // namespace minecraft
