/**
 * @file world/server/worldgen/main.cpp
 * @brief The world generator implementation
 * @author 60Trees_ (github.com/60Trees)
 * @detail
 * This file is responsible for actually generating
 * the world, and other worldgen related things.
 */
#include "main.hpp"

#include <FastNoise/FastNoise.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <mutex>
#include <random>
#include <vector>
#include "world/blocks/main.hpp"

struct OctaveConfig {
    long long scale;   // Wavelength in world units (e.g., 7500 down to 15)
    double amplitude;  // Height contribution in world units
};

struct BigOctave {
    BigInt scale;
    double amplitude;
};

namespace {
    // Define octaves once here; BigInt equivalents are derived automatically.
    constexpr std::array<OctaveConfig, 3> octave_configs = {{
        //{10000000000LL, 50000000.0},  // Mega-continents / planetary curvature scale
        //{1000000000LL, 8000000.0},    // Massive mountain ranges
        //{100000000LL, 1200000.0},     // Regional mountain chains
        //{10000000LL, 200000.0},       // Valleys & ridges
        //{150000LL, 4000.0},           // Hills
        {7500LL, 3200.0},  // Local terrain variation
        {150LL, 80.0},     // Boulders / rough ground
        {15LL, 10.0}       // Micro detail
    }};

    const std::vector<BigOctave> big_octaves = []() {
        std::vector<BigOctave> result;
        result.reserve(octave_configs.size());
        for (const auto& cfg : octave_configs) {
            result.push_back({BigInt(cfg.scale), cfg.amplitude});
        }
        return result;
    }();

    /// Anything whose coordinate is exactly representable as an int64 can skip the
    /// arbitrary-precision path without changing the result.
    const BigInt fast_limit = BigInt(1) << 53;

    // Helper to match the original [0.0, 1.0] clamped output range
    inline double normalize_noise(float raw_val) {
        return std::clamp(static_cast<double>(raw_val) * 0.5 + 0.5, -1.0, 1.0);
    }
}  // namespace

struct WorldGenImpl : WorldGen {
    tImplClass(WorldGen);

    FastNoise::SmartNode<FastNoise::Perlin> perlin;
    int seed = 0;

    void loop() override {}
    void quit() override {}

    /// @brief Single-column height for coordinates that fit in an int64.
    long long height_fast(long long x, long long z) const {
        if (x == 0 || z == 0) return 0;

        double total_height = 32.0;

        for (const auto& octave : octave_configs) {
            const long long ix = x / octave.scale;
            const long long iz = z / octave.scale;
            const double fx = static_cast<double>(x % octave.scale) / static_cast<double>(octave.scale);
            const double fz = static_cast<double>(z % octave.scale) / static_cast<double>(octave.scale);

            const float nx = static_cast<float>(static_cast<double>(ix % 65536) + fx);
            const float nz = static_cast<float>(static_cast<double>(iz % 65536) + fz);

            total_height += normalize_noise(perlin->GenSingle2D(nx, nz, seed)) * octave.amplitude;
        }

        return static_cast<long long>(std::floor(total_height));
    }

    /// @brief Arbitrary-precision fallback for callers outside the int64 range.
    BigInt height_big(const BigInt& x, const BigInt& z) const {
        if (x == 0 || z == 0) return 0;

        double total_height = 32.0;

        for (const auto& octave : big_octaves) {
            const BigInt ix = x / octave.scale;
            const BigInt iz = z / octave.scale;
            const double fx = (x % octave.scale).convert_to<double>() / octave.scale.convert_to<double>();
            const double fz = (z % octave.scale).convert_to<double>() / octave.scale.convert_to<double>();

            const float nx = static_cast<float>((ix % 65536).convert_to<double>() + fx);
            const float nz = static_cast<float>((iz % 65536).convert_to<double>() + fz);

            total_height += normalize_noise(perlin->GenSingle2D(nx, nz, seed)) * octave.amplitude;
        }

        return BigInt(std::floor(total_height));
    }

    BigInt get_height_at(const BigInt& x, const BigInt& z) override {
        if (x >= -fast_limit && x <= fast_limit && z >= -fast_limit && z <= fast_limit)
            return BigInt(height_fast(x.convert_to<long long>(), z.convert_to<long long>()));

        return height_big(x, z);
    }

    std::mutex speed_mutex;
    std::chrono::steady_clock::time_point speed_window_start = std::chrono::steady_clock::now();
    size_t completed_in_window = 0;

    BlockRegistry* blockregistry = nullptr;

    Tile air;
    Tile dirt;
    Tile stone;
    Tile test_block;

    void init() override {
        perlin = FastNoise::New<FastNoise::Perlin>();

        std::random_device rd;
        std::mt19937_64 rng(rd());
        const uint64_t full_seed = rng();
        seed = static_cast<int>(full_seed ^ (full_seed >> 32));
        console.log << "Seed: " << full_seed;

        blockregistry = &parent->application->get_subapp<RegistryList>().getmod<BlockRegistry>();

        air = {blockregistry->get_index("minecraft:air"), 0};
        dirt = {blockregistry->get_index("minecraft:dirt"), 0};
        stone = {blockregistry->get_index("minecraft:stone"), 0};
        test_block = {blockregistry->get_index("mineclone:test_block"), 0};
    }

    Chunk generate_chunk(ChunkIndex& index) override {
        const int width = static_cast<int>(*default_chunk_size);
        const long long scalar = 1ll << index.lod;
        const long long chunk_base_x = static_cast<long long>(index.pos.x) * width * scalar;
        const long long chunk_base_y = static_cast<long long>(index.pos.y) * width * scalar;
        const long long chunk_base_z = static_cast<long long>(index.pos.z) * width * scalar;
        Chunk result(*default_chunk_size);

        // Thread-local buffers avoid heap allocations on every chunk call regardless of chunk size
        thread_local std::vector<float> noise_grid;
        thread_local std::vector<double> height_grid;

        const size_t area = static_cast<size_t>(width) * static_cast<size_t>(width);
        noise_grid.resize(area);
        height_grid.assign(area, 32.0);

        // Compute the entire width x width heightmap in SIMD batches per octave
        for (const auto& octave : octave_configs) {
            const float frequency = 1.0f / static_cast<float>(octave.scale);

            // Wrap starting coordinates in block units to preserve float precision far from origin
            const long long wrap_period = 65536LL * octave.scale;
            const int start_x = static_cast<int>(chunk_base_x % wrap_period);
            const int start_z = static_cast<int>(chunk_base_z % wrap_period);

            if (scalar == 1) {
                // FastNoise2 multiplies (start_x + x) and (start_z + z) by `frequency` internally!
                perlin->GenUniformGrid2D(noise_grid.data(), start_x, start_z, width, width, frequency, seed);
            } else {
                // For LOD chunks (scalar > 1), pass explicit scaled positions
                thread_local std::vector<float> x_pos;
                thread_local std::vector<float> z_pos;
                x_pos.resize(area);
                z_pos.resize(area);

                for (int z = 0; z < width; ++z) {
                    const float fz = static_cast<float>(start_z + z * scalar) * frequency;
                    for (int x = 0; x < width; ++x) {
                        const size_t idx = static_cast<size_t>(z) * width + x;
                        x_pos[idx] = static_cast<float>(start_x + x * scalar) * frequency;
                        z_pos[idx] = fz;
                    }
                }

                perlin->GenPositionArray2D(
                    noise_grid.data(), static_cast<int>(area), x_pos.data(), z_pos.data(), 0.0f, 0.0f, seed);
            }

            for (size_t i = 0; i < area; ++i) {
                height_grid[i] += normalize_noise(noise_grid[i]) * octave.amplitude;
            }
        }
        for (int z = 0; z < width; ++z) {
            for (int x = 0; x < width; ++x) {
                const long long world_x = chunk_base_x + static_cast<long long>(x) * scalar;
                const long long world_z = chunk_base_z + static_cast<long long>(z) * scalar;

                // Preserve your x == 0 || z == 0 axis rule
                const long long height =
                    (world_x == 0 || world_z == 0)
                        ? 0LL
                        : static_cast<long long>(std::floor(height_grid[static_cast<size_t>(z) * width + x]));

                for (int y = 0; y < width; ++y) {
                    const long long world_y = chunk_base_y + static_cast<long long>(y) * scalar;
                    result.write(x, y, z, world_y < height ? test_block : air);
                }
            }
        }

        {
            std::lock_guard lock(speed_mutex);
            completed_in_window++;

            const auto now = std::chrono::steady_clock::now();
            const auto elapsed = std::chrono::duration<double>(now - speed_window_start).count();
            if (elapsed >= 1.0) {
                console.debug << "Worldgen throughput (chunks per second):\n"
                              << static_cast<double>(completed_in_window) / elapsed
                              << "\ntrials=" << completed_in_window;
                completed_in_window = 0;
                speed_window_start = now;
            }
        }

        return result;
    }
};

REGISTER_MOD(WorldGenImpl, WorldServer);
