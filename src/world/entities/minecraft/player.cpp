#include <glm/trigonometric.hpp>
#include <world/entities/main.hpp>
#include <base/fps_handler.hpp>
#include <base/controls.hpp>
#include <world/server/worldgen/main.hpp>
#include "triolib.hpp"
#include "world/client/main.hpp"
#include "world/client/mesh/main.hpp"
#include "world/shared.hpp"
#include <world/server/worldgen/main.hpp>

using namespace std;
using namespace triolib;

/// @brief Player entity
struct Player : Entity {
    entityClass("minecraft:player", Player);

    double err_margin = 0.1;
    double speed = 2;
    double sensitivity = 0.5;
    double increased_speed = 10;

    nlohmann::json dump(BaseClass& app) const override {
        nlohmann::json j = Entity::dump(app);
        j["err_margin"] = "player";
        j["speed"] = speed;
        j["sensitivity"] = sensitivity;
        return j;
    }

    static void update_controls(Entity& e, BaseClass& app) {
        InputHandler& input_handler = app.get<InputHandler>();
        Controls& controls = app.get<Controls>();
        double dt = app.get<FpsHandler>().dt;

        for (auto& [name, control] : controls.controls) {
            if (PushCtl* push = dynamic_cast<PushCtl*>(&controls[name]))
                e.controls.input[name].update(push->get_pressure(), dt);
            else
                e.controls.input[name].update(*control, dt);
        }
    }

    void tick_controls(BaseClass& app) override {
        Entity::tick_controls(app);
        const auto dt = app.get<FpsHandler>().dt;

        if (controls.input["sprint"])
            increased_speed += increased_speed * 2.0 * dt;
        else
            increased_speed = speed;
        double this_speed = speed * (controls.input["sprint"] ? increased_speed : 1);

        pos.y += controls.input["jump"].pressure * dt * this_speed;
        pos.y -= controls.input["sneak"].pressure * dt * this_speed;

        {
            double up = controls.input["look_up"].pressure - controls.input["look_down"].pressure;
            double right = controls.input["look_right"].pressure - controls.input["look_left"].pressure;

            // 0 = forward, -90 = down (-y), 90 = up (+y)
            pitch += up * sensitivity;
            if (pitch > 90 - err_margin) pitch = 90 - err_margin;
            if (pitch < err_margin - 90) pitch = err_margin - 90;

            // 0 = north (+x), 90 = east (+z), +-180 = south (-x), -90 = west (-z)
            yaw += right * sensitivity;
            yaw = std::fmod(yaw + 180.0, 360.0);
            if (yaw < 0) yaw += 360.0;
            yaw -= 180.0;
        }

        {
            double forward = controls.input["forward"].pressure - controls.input["backward"].pressure;
            double right = controls.input["right"].pressure - controls.input["left"].pressure;

            double len = std::hypot(forward, right);
            if (len > 1.0) {
                forward /= len;
                right /= len;
            }

            double rad_yaw = glm::radians(yaw);
            double s = glm::sin(rad_yaw), c = glm::cos(rad_yaw);

            pos.x += (forward * c - right * s) * this_speed * dt;
            pos.z += (forward * s + right * c) * this_speed * dt;
        }
    }

    Player(const Player& other) : Entity(other) {}
    Player(std::string id) : Entity(id, EntityControls({}, update_controls)) { pitch = -30.0; }
    Player(const nlohmann::json& data, BaseClass& app) : Entity(data, app) { controls.tick_func = update_controls; }

    void spawn(triolib::BaseClass& app) override {
        auto& w = app.get<WorldServer>();
        w.bubble.owner = index;
        pos.x = 1.0;
        pos.z = 1.0;
        pos.y = w.get<WorldGen>().get_height_at(1, 1).convert_to<double>() + 2.0;
    }

    void tick(triolib::BaseClass& app) override {
        return;
        auto& client = app.get<WorldClient>();
        shared_lock __(client.chunks_mutex);
        const int chunkwidth = client.host->lod_descriptors[0].width;
        int bx = static_cast<int>(floor(pos.x));
        int by = static_cast<int>(floor(pos.y));
        int bz = static_cast<int>(floor(pos.z));
        auto floor_div = [](int a, int b) {
            int q = a / b;
            int r = a % b;
            return (r != 0 && ((r < 0) != (b < 0))) ? q - 1 : q;
        };
        auto floor_mod = [](int a, int b) {
            int r = a % b;
            return r < 0 ? r + b : r;
        };
        ChunkPos own_chunk_pos = {floor_div(bx, chunkwidth), floor_div(by, chunkwidth), floor_div(bz, chunkwidth)};
        {
            if (!client.chunks.contains(ChunkIndex{own_chunk_pos, 0})) return;
            auto own_chunk = client.chunks.at(ChunkIndex{own_chunk_pos, 0});
            unique_lock __(own_chunk->mutex);
            own_chunk->write(floor_mod(bx, chunkwidth), floor_mod(by, chunkwidth), floor_mod(bz, chunkwidth),
                {app.get<RegistryList>().get_registry("minecraft:block").get_index("minecraft:dirt"), 0});
        }

        auto& mesh_handler = client.get<WorldMeshHandler>();
        unique_lock __(mesh_handler.chunks_to_mesh_mutex);
        mesh_handler.chunks_to_mesh.emplace_front(own_chunk_pos, 0);
    }

    double camera_priority(BaseClass&) const override { return 1.0; }
} REGISTER_ENTITY(Player, "minecraft:player");

struct PlayerSpawner : triolib::BaseClass {
    tImplClass(PlayerSpawner, triolib::BaseClass);
    // runs after everything
    bool order_init_goes_after(const triolib::BaseClass* other) const override { return true; }
    void init() override { parent->get<EntityList>().spawn_entity("minecraft:player", "p.MainPlayer"); }
    void loop() override {}
    void quit() override {}
} REGISTER_CLASS(PlayerSpawner, parent<WorldServer>);
