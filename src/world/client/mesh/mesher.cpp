/**
 * @file world/client/mesh/mesher.cpp
 * @brief The chunk mesher implementation
 * @author 60Trees_ (github.com/60Trees)
 * @detail
 * This file is responsible for building
 * the mesh for a chunk, given the chunk and its neighbors.
 *
 * Block geometry comes from the vanilla blockstate/model JSON files loaded from the
 * client jar instead of assuming that every block is a full stone cube.
 */

#include "main.hpp"
#include "templates/assets/blockstates.hpp"
#include "templates/assets/models/block.hpp"
#include "world/blocks/main.hpp"

#include <algorithm>
#include <array>
#include <bitset>
#include <chrono>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <limits>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

using namespace std;

namespace {
    using ModelBlock = assets::models::block;
    using ModelRef = assets::blockstates::model_ref;

    /// Face order used by block models and by \ref BlockVertex.
    enum FaceDirection : int { DIR_DOWN = 0, DIR_UP = 1, DIR_NORTH = 2, DIR_SOUTH = 3, DIR_WEST = 4, DIR_EAST = 5 };

    constexpr array<glm::vec3, 6> direction_vectors = {{{0.0f, -1.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, -1.0f},
        {0.0f, 0.0f, 1.0f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}}};

    constexpr array<const char*, 6> direction_names = {"down", "up", "north", "south", "west", "east"};

    /// Direction used for the static terrain cardinal shading.
    constexpr array<uint16_t, 6> direction_light = {36000, 65535, 40000, 44000, 48000, 52000};

    optional<int> direction_from_name(string_view name) {
        for (int direction = 0; direction < 6; ++direction)
            if (name == direction_names[direction]) return direction;
        return nullopt;
    }

    int dominant_direction(const glm::vec3& vector) {
        int best = DIR_UP;
        float best_dot = -numeric_limits<float>::max();
        for (int direction = 0; direction < 6; ++direction) {
            const float dot = glm::dot(vector, direction_vectors[direction]);
            if (dot > best_dot) {
                best_dot = dot;
                best = direction;
            }
        }
        return best;
    }

    /// The four vertices of a cuboid face, in the same order Minecraft's FaceInfo uses.
    /// Coordinates are still in model space (`0..16`).
    array<glm::vec3, 4> face_corners(int direction, const glm::vec3& from, const glm::vec3& to) {
        switch (direction) {
            case DIR_DOWN:
                return {
                    {{from.x, from.y, to.z}, {from.x, from.y, from.z}, {to.x, from.y, from.z}, {to.x, from.y, to.z}}};
            case DIR_UP:
                return {{{from.x, to.y, from.z}, {from.x, to.y, to.z}, {to.x, to.y, to.z}, {to.x, to.y, from.z}}};
            case DIR_NORTH:
                return {
                    {{to.x, to.y, from.z}, {to.x, from.y, from.z}, {from.x, from.y, from.z}, {from.x, to.y, from.z}}};
            case DIR_SOUTH:
                return {{{from.x, to.y, to.z}, {from.x, from.y, to.z}, {to.x, from.y, to.z}, {to.x, to.y, to.z}}};
            case DIR_WEST:
                return {
                    {{from.x, to.y, from.z}, {from.x, from.y, from.z}, {from.x, from.y, to.z}, {from.x, to.y, to.z}}};
            case DIR_EAST:
                return {{{to.x, to.y, to.z}, {to.x, from.y, to.z}, {to.x, from.y, from.z}, {to.x, to.y, from.z}}};
        }
        return {};
    }

    /// Default UVs, exactly as FaceBakery.defaultFaceUV derives them from the element
    /// bounds. Values are in texture pixels (`0..16`).
    array<float, 4> default_face_uv(int direction, const glm::vec3& from, const glm::vec3& to) {
        switch (direction) {
            case DIR_DOWN:
                return {from.x, 16.0f - to.z, to.x, 16.0f - from.z};
            case DIR_UP:
                return {from.x, from.z, to.x, to.z};
            case DIR_NORTH:
                return {16.0f - to.x, 16.0f - to.y, 16.0f - from.x, 16.0f - from.y};
            case DIR_SOUTH:
                return {from.x, 16.0f - to.y, to.x, 16.0f - from.y};
            case DIR_WEST:
                return {from.z, 16.0f - to.y, to.z, 16.0f - from.y};
            case DIR_EAST:
                return {16.0f - to.z, 16.0f - to.y, 16.0f - from.z, 16.0f - from.y};
        }
        return {0.0f, 0.0f, 16.0f, 16.0f};
    }

    /// CuboidFace.UVs.getVertexU/getVertexV combined with Quadrant.rotateVertexIndex.
    void face_uv(const array<float, 4>& uv, int rotation, int vertex, float& u, float& v) {
        const int shifted = (vertex + (rotation / 90)) % 4;
        u = (shifted == 0 || shifted == 1 ? uv[0] : uv[2]) / 16.0f;
        v = (shifted == 0 || shifted == 3 ? uv[1] : uv[3]) / 16.0f;
    }

    struct BakedFace {
        array<glm::vec3, 4> positions{};
        array<glm::vec2, 4> uvs{};
        glm::vec3 normal{0.0f};
        /// Normalised atlas rectangle: `{u0, v0, width, height}`.
        glm::vec4 atlas_rect{0.0f, 0.0f, 1.0f, 1.0f};
        uint16_t light = 65535;
        /// Index into \ref direction_vectors, or -1 when the face is never culled.
        int cull_direction = -1;
    };

    struct BakedModel {
        vector<BakedFace> faces;
        /// For each direction, whether this model completely covers that block face.
        /// Used to decide whether a neighbouring block hides a culling face.
        bitset<6> covers{};
    };

    struct BlockVariants {
        vector<BakedModel> models;
        vector<int> weights;
        int total_weight = 0;
    };

    uint64_t position_hash(int x, int y, int z) {
        uint64_t hash = static_cast<uint32_t>(x) * 0x9e3779b97f4a7c15ull;
        hash ^= static_cast<uint32_t>(y) * 0xc2b2ae3d27d4eb4full + (hash << 6) + (hash >> 2);
        hash ^= static_cast<uint32_t>(z) * 0x165667b19e3779f9ull + (hash << 6) + (hash >> 2);
        return hash;
    }

    const BakedModel* pick_variant(const BlockVariants& variants, int x, int y, int z) {
        if (variants.models.empty()) return nullptr;
        if (variants.models.size() == 1) return &variants.models.front();

        const auto total = max(variants.total_weight, 1);
        int choice = static_cast<int>(position_hash(x, y, z) % static_cast<uint64_t>(total));
        for (size_t i = 0; i < variants.models.size(); ++i) {
            choice -= max(variants.weights[i], 0);
            if (choice < 0) return &variants.models[i];
        }
        return &variants.models.back();
    }

    /// Texture values in models are resource locations such as `minecraft:block/stone`.
    string texture_path_from_id(string_view id) {
        string resource(id);
        string name_space = "minecraft";
        string path = resource;

        if (const auto colon = resource.find(':'); colon != string::npos) {
            name_space = resource.substr(0, colon);
            path = resource.substr(colon + 1);
        }

        if (path.starts_with("textures/")) path.erase(0, string("textures/").size());
        return "assets/" + name_space + "/textures/" + path + ".png";
    }

    optional<string> resolve_texture_id(const ModelBlock::Textures& textures, string_view reference, int depth = 0) {
        if (reference.empty() || depth > 16) return nullopt;

        if (reference.front() != '#') return string(reference);

        const string name(reference.substr(1));
        const auto it = textures.texture_variables.find(name);
        if (it == textures.texture_variables.end()) return nullopt;

        if (const auto* value = get_if<string>(&it->second)) return resolve_texture_id(textures, *value, depth + 1);
        if (const auto* value = get_if<ModelBlock::Textures::TextureVariable>(&it->second))
            return resolve_texture_id(textures, value->sprite, depth + 1);
        return nullopt;
    }

    optional<glm::vec4> find_atlas_rect(ResourceHandler& resources, string_view texture_id) {
        const auto found = resources.resources.find_texture(texture_path_from_id(texture_id));
        if (!found) return nullopt;

        const auto& [image, rect] = *found;
        if (!image || image->width <= 0 || image->height <= 0) return nullopt;

        const auto width = static_cast<float>(image->width);
        const auto height = static_cast<float>(image->height);
        return glm::vec4(static_cast<float>(rect.first.x) / width, static_cast<float>(rect.first.y) / height,
            static_cast<float>(rect.second.x - rect.first.x) / width,
            static_cast<float>(rect.second.y - rect.first.y) / height);
    }

    const nlohmann::json* try_get_json(ResourceHandler& resources, string_view path) {
        if (path.empty()) return nullptr;
        string key(path);
        if (key.starts_with("assets/")) key.erase(0, string("assets/").size());

        const auto* resource = resources.resources.try_get(key);
        if (!resource || resource->type != ResourceHandler::ResourceType::JSON) return nullptr;
        return &resource->json();
    }

    glm::mat4 element_rotation_matrix(const ModelBlock::Element::Rotation& rotation, bool& has_rotation) {
        has_rotation = false;
        glm::mat4 result(1.0f);

        if (!rotation.axis.empty() && rotation.angle != 0.0f) {
            glm::vec3 axis(0.0f);
            if (rotation.axis == "x")
                axis.x = 1.0f;
            else if (rotation.axis == "y")
                axis.y = 1.0f;
            else if (rotation.axis == "z")
                axis.z = 1.0f;
            else
                return result;

            result = glm::rotate(result, glm::radians(rotation.angle), axis);
            has_rotation = true;
        } else if (rotation.x != 0.0f || rotation.y != 0.0f || rotation.z != 0.0f) {
            result = glm::rotate(result, glm::radians(rotation.z), glm::vec3(0.0f, 0.0f, 1.0f));
            result = glm::rotate(result, glm::radians(rotation.y), glm::vec3(0.0f, 1.0f, 0.0f));
            result = glm::rotate(result, glm::radians(rotation.x), glm::vec3(1.0f, 0.0f, 0.0f));
            has_rotation = true;
        }

        if (!has_rotation || !rotation.rescale) return result;

        // Minecraft scales the rotated element by 1 / max(abs(axis column)) per axis so
        // diagonal elements (crosses, etc.) still reach the block boundary.
        glm::vec3 scale(1.0f);
        for (int axis = 0; axis < 3; ++axis) {
            const glm::vec3 column(result[axis]);
            const float largest = max({std::abs(column.x), std::abs(column.y), std::abs(column.z), 1e-6f});
            scale[axis] = 1.0f / largest;
        }
        return result * glm::scale(glm::mat4(1.0f), scale);
    }

    glm::mat4 blockstate_rotation_matrix(const ModelRef* ref) {
        glm::mat4 result(1.0f);
        if (!ref) return result;

        if (ref->x != 0) result = glm::rotate(result, glm::radians(static_cast<float>(ref->x)), glm::vec3(1, 0, 0));
        if (ref->y != 0) result = glm::rotate(result, glm::radians(static_cast<float>(ref->y)), glm::vec3(0, 1, 0));
        if (ref->z != 0) result = glm::rotate(result, glm::radians(static_cast<float>(ref->z)), glm::vec3(0, 0, 1));
        return result;
    }

    BakedModel make_cube_model(ResourceHandler& resources, string_view texture_id, const glm::vec4& fallback_rect) {
        BakedModel model;
        const glm::vec4 atlas_rect = find_atlas_rect(resources, texture_id).value_or(fallback_rect);
        const glm::vec3 from(0.0f);
        const glm::vec3 to(16.0f);

        for (int direction = 0; direction < 6; ++direction) {
            BakedFace face;
            const auto corners = face_corners(direction, from, to);
            for (int vertex = 0; vertex < 4; ++vertex) {
                face.positions[vertex] = corners[vertex] / 16.0f;
                face_uv({0.0f, 0.0f, 16.0f, 16.0f}, 0, vertex, face.uvs[vertex].x, face.uvs[vertex].y);
            }
            face.normal = direction_vectors[direction];
            face.atlas_rect = atlas_rect;
            face.light = direction_light[direction];
            face.cull_direction = direction;
            model.faces.push_back(face);
            model.covers.set(direction);
        }
        return model;
    }

    BakedModel bake_model(
        ResourceHandler& resources, const ModelBlock& source, const ModelRef* ref, const glm::vec4& fallback_rect) {
        BakedModel result;

        const glm::mat4 block_rotation = blockstate_rotation_matrix(ref);
        const glm::mat3 block_rotation_basis(block_rotation);
        constexpr glm::vec3 block_center(0.5f);

        for (const auto& element : source.elements) {
            bool has_element_rotation = false;
            const glm::mat4 element_rotation = element_rotation_matrix(element.rotation, has_element_rotation);
            const glm::mat3 element_rotation_basis(element_rotation);
            const glm::vec3 rotation_origin = element.rotation.origin / 16.0f;

            for (int direction = 0; direction < 6; ++direction) {
                const auto& model_face = element.faces[direction];
                if (model_face.texture.empty()) continue;

                const auto texture_id = resolve_texture_id(source.textures, model_face.texture);
                if (!texture_id) continue;

                auto atlas_rect = find_atlas_rect(resources, *texture_id);
                if (!atlas_rect) {
                    console.err << "Missing texture for block model face: " << *texture_id;
                    atlas_rect = fallback_rect;
                }

                array<float, 4> uv{};
                if (model_face.uv) {
                    // `glm::mat2x2` stores `[u0, v0]` in column 0 and `[u1, v1]` in column 1.
                    uv = {(*model_face.uv)[0].x, (*model_face.uv)[0].y, (*model_face.uv)[1].x, (*model_face.uv)[1].y};
                } else {
                    uv = default_face_uv(direction, element.from, element.to);
                }

                BakedFace face;
                face.atlas_rect = *atlas_rect;

                const auto corners = face_corners(direction, element.from, element.to);
                for (int vertex = 0; vertex < 4; ++vertex) {
                    glm::vec3 position = corners[vertex] / 16.0f;

                    if (has_element_rotation)
                        position =
                            rotation_origin + glm::vec3(element_rotation * glm::vec4(position - rotation_origin, 0.0f));
                    if (ref && (ref->x != 0 || ref->y != 0 || ref->z != 0))
                        position = block_center + glm::vec3(block_rotation * glm::vec4(position - block_center, 0.0f));

                    face.positions[vertex] = position;
                    face_uv(uv, model_face.rotation, vertex, face.uvs[vertex].x, face.uvs[vertex].y);
                }

                const glm::vec3 edge_a = face.positions[1] - face.positions[0];
                const glm::vec3 edge_b = face.positions[2] - face.positions[0];
                const glm::vec3 normal = glm::cross(edge_a, edge_b);
                if (glm::dot(normal, normal) < 1e-12f) continue;
                face.normal = glm::normalize(normal);

                int shade_direction = dominant_direction(face.normal);
                if (element.shade_direction_override) {
                    if (const auto override_direction = direction_from_name(*element.shade_direction_override))
                        shade_direction = *override_direction;
                }
                face.light = direction_light[shade_direction];

                if (model_face.cullface) {
                    if (const auto cull_direction = direction_from_name(*model_face.cullface)) {
                        const glm::vec3 rotated =
                            block_rotation_basis * (element_rotation_basis * direction_vectors[*cull_direction]);
                        face.cull_direction = dominant_direction(rotated);
                    }
                }

                result.faces.push_back(face);
            }
        }

        // A face covers its whole block side when it is on this block's boundary and
        // spans the other two axes completely. Full cubes cover all six sides; slabs
        // cover only the sides their cuboid actually reaches.
        constexpr float epsilon = 1e-4f;
        constexpr array<int, 6> axis_for_direction = {1, 1, 2, 2, 0, 0};
        for (const auto& face : result.faces) {
            const int direction = dominant_direction(face.normal);
            if (glm::dot(face.normal, direction_vectors[direction]) < 0.999f) continue;

            const int axis = axis_for_direction[direction];
            const float boundary = (direction % 2 == 0) ? 0.0f : 1.0f;

            bool on_boundary = true;
            for (const auto& position : face.positions)
                if (std::abs(position[axis] - boundary) > epsilon) on_boundary = false;
            if (!on_boundary) continue;

            float minimum[3] = {
                numeric_limits<float>::max(), numeric_limits<float>::max(), numeric_limits<float>::max()};
            float maximum[3] = {
                -numeric_limits<float>::max(), -numeric_limits<float>::max(), -numeric_limits<float>::max()};
            for (const auto& position : face.positions)
                for (int other_axis = 0; other_axis < 3; ++other_axis) {
                    minimum[other_axis] = min(minimum[other_axis], position[other_axis]);
                    maximum[other_axis] = max(maximum[other_axis], position[other_axis]);
                }

            bool spans = true;
            for (int other_axis = 0; other_axis < 3; ++other_axis) {
                if (other_axis == axis) continue;
                if (minimum[other_axis] > epsilon || maximum[other_axis] < 1.0f - epsilon) spans = false;
            }
            if (spans) result.covers.set(direction);
        }

        return result;
    }
}  // namespace

// The actual chunk mesher. Should not deal with any thread shenadigans,
// it is already passed in via the parameters
struct WorldMesherImpl : WorldMesher {
    tImplClass(WorldMesher);

    std::mutex speed_mutex;
    chrono::steady_clock::time_point speed_window_start = chrono::steady_clock::now();
    size_t completed_in_window = 0;

    BlockRegistry* blockregistry = nullptr;
    /// @brief Parsed blockstate/model data per block registry index. Built once during
    /// init and only read by the meshing worker threads afterwards.
    unordered_map<RegistryUint, BlockVariants> models;
    glm::vec4 fallback_texture_rect{0.0f, 0.0f, 1.0f, 1.0f};

    void build_models() {
        models.clear();
        if (!blockregistry) return;

        auto* resources = &parent->application->getmod<ResourceHandler>();
        if (!resources->has_loaded) {
            console.err << "Cannot build block models before resources have loaded";
            return;
        }

        if (const auto stone_rect = find_atlas_rect(*resources, "minecraft:block/stone"))
            fallback_texture_rect = *stone_rect;

        unordered_map<string, optional<ModelBlock>> loaded_models;

        const auto load_model = [&](const string& id) -> const ModelBlock* {
            auto it = loaded_models.find(id);
            if (it == loaded_models.end()) {
                optional<ModelBlock> model;
                try {
                    model = assets::models::get_block_model_id(parent->application, id);
                } catch (const exception& e) {
                    console.err << "Failed to load block model " << id << ":\n" << e.what();
                }
                it = loaded_models.emplace(id, std::move(model)).first;
            }
            return it->second ? &*it->second : nullptr;
        };

        const auto add_ref = [&](const ModelRef& ref, BakedModel& destination) {
            const ModelBlock* model = load_model(ref.model);
            if (!model) return;
            auto baked = bake_model(*resources, *model, &ref, fallback_texture_rect);
            destination.faces.insert(destination.faces.end(), make_move_iterator(baked.faces.begin()),
                make_move_iterator(baked.faces.end()));
            destination.covers |= baked.covers;
        };

        for (const auto& [index, entry] : blockregistry->entries) {
            const auto* block = dynamic_cast<const Block*>(entry.get());
            if (!block) continue;

            BlockVariants variants;
            bool built_from_blockstate = false;

            try {
                const auto* blockstate_json = try_get_json(*resources, block->get_blockstate());
                if (blockstate_json) {
                    const auto blockstate = assets::blockstates::from_json(*blockstate_json);

                    if (blockstate.has_variants() && !blockstate.variants.empty()) {
                        // This engine does not store blockstate properties yet, so pick
                        // the empty/default variant (or the first one if every variant
                        // requires properties, e.g. grass_block's snowy=false).
                        const auto* list = &blockstate.variants.begin()->second;
                        if (const auto empty = blockstate.variants.find(""); empty != blockstate.variants.end())
                            list = &empty->second;

                        for (const auto& ref : list->models) {
                            BakedModel baked;
                            add_ref(ref, baked);
                            if (baked.faces.empty()) continue;
                            variants.models.push_back(std::move(baked));
                            variants.weights.push_back(max(ref.weight, 1));
                            variants.total_weight += max(ref.weight, 1);
                        }
                        built_from_blockstate = !variants.models.empty();
                    }

                    if (!built_from_blockstate && blockstate.has_multipart()) {
                        assets::blockstates::properties properties;
                        BakedModel combined;
                        for (const auto* ref : blockstate.resolve(properties, 0))
                            if (ref) add_ref(*ref, combined);

                        if (!combined.faces.empty()) {
                            variants.models.push_back(std::move(combined));
                            variants.weights.push_back(1);
                            variants.total_weight = 1;
                            built_from_blockstate = true;
                        }
                    }
                }
            } catch (const exception& e) {
                console.err << "Failed to read blockstate for " << block->resid << ":\n" << e.what();
            }

            // A blockstate may legitimately produce no geometry (air). Only use the
            // fallbacks when the JSON could not be read at all.
            if (!built_from_blockstate) {
                if (const auto* model = load_model(block->get_block_model())) {
                    BakedModel baked = bake_model(*resources, *model, nullptr, fallback_texture_rect);
                    if (!baked.faces.empty()) {
                        variants.models.push_back(std::move(baked));
                        variants.weights.push_back(1);
                        variants.total_weight = 1;
                    }
                } else {
                    // Last resort for blocks without assets: a cube using the block's
                    // own texture, never another block's texture.
                    string texture_id = block->resid;
                    if (const auto colon = texture_id.find(':'); colon != string::npos)
                        texture_id = texture_id.substr(0, colon + 1) + "block/" + texture_id.substr(colon + 1);
                    else
                        texture_id = "minecraft:block/" + texture_id;

                    BakedModel baked = make_cube_model(*resources, texture_id, fallback_texture_rect);
                    variants.models.push_back(std::move(baked));
                    variants.weights.push_back(1);
                    variants.total_weight = 1;
                }
            }

            models.emplace(index, std::move(variants));
        }
    }

    void init() override {
        WorldMesher::init();
        blockregistry = &parent->application->get_subapp<RegistryList>().getmod<BlockRegistry>();
        build_models();
    }

    ChunkMesh mesh_chunk(
        ChunkIndex ownpos, shared_ptr<const Chunk> own, const array<shared_ptr<Chunk>, 6>& neighbors) override {
        if (!own) return {};

        vector<BlockVertex> mesh;
        // Rough upper bound for a terrain surface; the vector grows if a chunk has more faces.
        mesh.reserve(own->size() * own->size() * 6);
        const auto width = static_cast<int>(own->size());

        // A block at LOD n is drawn `scale` times larger, so its face covers `scale`
        // texture tiles in each direction. Keep the texture density identical at every
        // LOD by repeating the tile once per world unit.
        const auto lod_scale = host->lod_descriptors.at(ownpos.lod).scale;
        if (lod_scale < 1 || lod_scale > 255)
            throw std::runtime_error("LOD scale does not fit in the 8-bit texture repeat field");
        const auto repeat = static_cast<uint8_t>(lod_scale);

        const auto world_coordinate = [&](int local, int axis) {
            const int chunk_coordinate = axis == 0 ? ownpos.pos.x : (axis == 1 ? ownpos.pos.y : ownpos.pos.z);
            return chunk_coordinate * width + local;
        };

        const auto to_vertex_coordinate = [](float value) {
            return static_cast<uint16_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 65535.0f));
        };

        const auto add_baked_face = [&](const BakedFace& face, int block_x, int block_y, int block_z) {
            constexpr array<unsigned, 6> indices{0, 1, 2, 0, 2, 3};
            const auto atlas_u0 = to_vertex_coordinate(face.atlas_rect.x);
            const auto atlas_v0 = to_vertex_coordinate(face.atlas_rect.y);
            const auto atlas_u1 = to_vertex_coordinate(face.atlas_rect.x + face.atlas_rect.z);
            const auto atlas_v1 = to_vertex_coordinate(face.atlas_rect.y + face.atlas_rect.w);

            for (const auto i : indices) {
                const auto& position = face.positions[i];
                const auto& uv = face.uvs[i];
                mesh.push_back({position.x + static_cast<float>(block_x), position.y + static_cast<float>(block_y),
                    position.z + static_cast<float>(block_z), face.light, uv.x, uv.y, repeat, repeat, atlas_u0,
                    atlas_v0, atlas_u1, atlas_v1, 0, 0, 0});
            }
        };

        const auto should_cull = [&](int x, int y, int z, int direction) {
            const auto offset = direction_vectors[direction];
            const int nx = x + static_cast<int>(offset.x);
            const int ny = y + static_cast<int>(offset.y);
            const int nz = z + static_cast<int>(offset.z);

            const Chunk* chunk = own.get();
            if (nx < 0)
                chunk = neighbors[5].get();
            else if (nx >= width)
                chunk = neighbors[4].get();
            else if (ny < 0)
                chunk = neighbors[1].get();
            else if (ny >= width)
                chunk = neighbors[0].get();
            else if (nz < 0)
                chunk = neighbors[3].get();
            else if (nz >= width)
                chunk = neighbors[2].get();
            if (!chunk) return false;

            const auto local = [width](int coordinate) {
                if (coordinate < 0) return coordinate + width;
                if (coordinate >= width) return coordinate - width;
                return coordinate;
            };
            const Tile tile = chunk->at(local(nx), local(ny), local(nz));
            // Null means the neighbour data is broken/missing, not that it is empty.
            // Treat it as solid so the resulting hole is caused by the bug, not by
            // us silently refusing to cull against it.
            if (!tile) return true;

            const auto block = models.find(tile.id);
            if (block == models.end()) return false;

            const auto* model =
                pick_variant(block->second, world_coordinate(nx, 0), world_coordinate(ny, 1), world_coordinate(nz, 2));
            return model && model->covers.test(static_cast<size_t>(direction));
        };

        for (int x = 0; x < width; x++)
            for (int y = 0; y < width; y++)
                for (int z = 0; z < width; z++) {
                    const Tile tile = own->at(x, y, z);
                    if (!tile) continue;

                    const auto block = models.find(tile.id);
                    if (block == models.end()) continue;

                    const auto* model = pick_variant(
                        block->second, world_coordinate(x, 0), world_coordinate(y, 1), world_coordinate(z, 2));
                    if (!model) continue;

                    for (const auto& face : model->faces) {
                        if (face.cull_direction >= 0 && should_cull(x, y, z, face.cull_direction)) continue;
                        add_baked_face(face, x, y, z);
                    }
                }

        {
            std::lock_guard lock(speed_mutex);
            completed_in_window++;

            const auto now = chrono::steady_clock::now();
            const auto elapsed = chrono::duration<double>(now - speed_window_start).count();
            if (elapsed >= 1.0) {
                console.debug << "Mesher throughput (chunks per second):\n"
                              << static_cast<double>(completed_in_window) / elapsed
                              << "\ntrials=" << completed_in_window;
                completed_in_window = 0;
                speed_window_start = now;
            }
        }

        // Empty terrain (sky/underground) keeps a 6144-vertex reserve (~147 KiB) alive
        // for every chunk. At high view distances that is gigabytes of unused memory,
        // so hand it back. The mesh entry itself must stay present: the renderer treats
        // an existing empty mesh as "meshed".
        if (mesh.empty()) vector<BlockVertex>().swap(mesh);

        return {std::move(mesh), {}};
    }
} REGISTER_MOD(WorldMesherImpl, WorldClient);
