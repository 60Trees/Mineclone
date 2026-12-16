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
#include <string>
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

    // Density curve settings. `distance` is measured in blocks from the height layer:
    // positive below the surface, negative above it.
    //
    // `FractalFBm` output is fairly quiet: measured over a 32^3 chunk it stays within
    // roughly [-0.35, 0.28] with a standard deviation near 0.13. The raw values are
    // therefore scaled up before being compared against the density curve, otherwise the
    // 3D term can never overpower the rock density and the terrain looks purely 2D.
    /// Scale applied to the raw 3D noise to bring its spread up to roughly +-1.
    constexpr double cave_amplitude = 4.0;
    /// Hard limit on the scaled noise so a rare outlier octave cannot punch huge shafts.
    constexpr double cave_clamp = 1.55;
    /// Wavelength, in blocks, of the coarsest cave octave.
    constexpr float cave_scale = 48.0f;
    /// Resolution of the sampled 3D noise grid, in blocks per cell at LOD 0. The noise is
    /// trilinearly interpolated between cells, so this trades small-scale detail for
    /// generation speed. 2 keeps caves reasonably detailed without sampling every block.
    constexpr int cave_cell_size = 2;

    /// @brief Control points of the density curve, sorted by signed distance.
    /// @detail The curve is deliberately steep next to the surface, so the 3D noise only
    /// nudges the surface a couple of blocks, then flattens out with depth. Combined with
    /// the noise, the result is a solid crust with occasional openings, progressively
    /// larger cave systems below, and sealed air above.
    struct DensityPoint {
        double distance;
        double density;
    };
    constexpr std::array<DensityPoint, 16> density_points = {{
        {-1.0e9, -2.2},  // deep air is always sealed
        {-14.0, -1.9},
        {-8.0, -1.2},
        {-4.0, -0.6},
        {-1.5, 0.0},  // the height layer sits approximately here
        {0.0, 0.45},  // top solid block of the old heightmap terrain
        {4.0, 0.95},  // dense crust: only the strongest noise carves a hole
        {9.0, 0.95},
        {16.0, 0.80},
        {26.0, 0.9},
        {40.0, 0.9},  // caves become common
        {60.0, -0.80},
        {90.0, -0.55},
        {140.0, -0.20},
        {220.0, -0.13},  // very deep: mostly open cavern with pillars
        {230, 0.45},
    }};

    /// @brief Maps the signed distance to the surface to a terrain density.
    inline double density_curve(double distance) {
        if (distance <= density_points.front().distance) return density_points.front().density;
        if (distance >= density_points.back().distance) return density_points.back().density;

        for (size_t i = 1; i < density_points.size(); ++i) {
            const DensityPoint& a = density_points[i - 1];
            const DensityPoint& b = density_points[i];
            if (distance <= b.distance) {
                const double t = (distance - a.distance) / (b.distance - a.distance);
                return a.density + (b.density - a.density) * t;
            }
        }
        return density_points.back().density;
    }
}  // namespace

struct WorldGenImpl : WorldGen {
    tImplClass(WorldGenImpl, WorldGen);

    FastNoise::SmartNode<FastNoise::Perlin> perlin;
    FastNoise::SmartNode<FastNoise::FractalFBm> cave_noise;
    int seed = 0;
    int cave_seed = 0;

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

        cave_noise = FastNoise::New<FastNoise::FractalFBm>();
        cave_noise->SetSource(FastNoise::New<FastNoise::Perlin>());
        cave_noise->SetOctaveCount(3);
        cave_noise->SetLacunarity(2.0f);
        cave_noise->SetGain(0.5f);

        std::random_device rd;
        std::mt19937_64 rng(rd());
        const uint64_t full_seed = rng();
        seed = static_cast<int>(full_seed ^ (full_seed >> 32));
        cave_seed = seed ^ static_cast<int>(0x9e3779b9u);
        console.log << "Seed: " << full_seed;

        blockregistry = &parent->application->get<RegistryList>().get<BlockRegistry>();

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
        thread_local std::vector<float> cave_grid;
        thread_local std::vector<float> cave_x;
        thread_local std::vector<float> cave_y;
        thread_local std::vector<float> cave_z;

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

        // Sample the 3D cave noise on a coarse grid and interpolate between cells. This
        // gives connected cave systems while avoiding a full noise evaluation per block.
        const int cave_nodes = width / cave_cell_size + 1;
        const size_t cave_node_volume =
            static_cast<size_t>(cave_nodes) * static_cast<size_t>(cave_nodes) * static_cast<size_t>(cave_nodes);
        cave_grid.resize(cave_node_volume);
        cave_x.resize(cave_node_volume);
        cave_y.resize(cave_node_volume);
        cave_z.resize(cave_node_volume);

        const float cave_frequency = 1.0f / cave_scale;
        const long long cave_wrap_period = 65536LL * static_cast<long long>(cave_scale);
        const long long start_x = chunk_base_x % cave_wrap_period;
        const long long start_y = chunk_base_y % cave_wrap_period;
        const long long start_z = chunk_base_z % cave_wrap_period;

        {
            const long long node_step = static_cast<long long>(cave_cell_size) * scalar;
            size_t i = 0;
            for (int z = 0; z < cave_nodes; ++z) {
                for (int y = 0; y < cave_nodes; ++y) {
                    for (int x = 0; x < cave_nodes; ++x, ++i) {
                        cave_x[i] =
                            static_cast<float>(start_x + static_cast<long long>(x) * node_step) * cave_frequency;
                        cave_y[i] =
                            static_cast<float>(start_y + static_cast<long long>(y) * node_step) * cave_frequency;
                        cave_z[i] =
                            static_cast<float>(start_z + static_cast<long long>(z) * node_step) * cave_frequency;
                    }
                }
            }
        }

        cave_noise->GenPositionArray3D(cave_grid.data(), static_cast<int>(cave_node_volume), cave_x.data(),
            cave_y.data(), cave_z.data(), 0.0f, 0.0f, 0.0f, cave_seed);

        const auto node_index = [cave_nodes](int x, int y, int z) {
            return static_cast<size_t>(x) + static_cast<size_t>(y) * cave_nodes +
                   static_cast<size_t>(z) * cave_nodes * cave_nodes;
        };
        const auto sample_cave = [&](int x, int y, int z) {
            return std::clamp(static_cast<double>(cave_grid[node_index(x, y, z)]), -1.0, 1.0);
        };
        const auto lerp = [](double a, double b, double t) { return a + (b - a) * t; };

        for (int z = 0; z < width; ++z) {
            const int nz = z / cave_cell_size;
            const double tz = static_cast<double>(z % cave_cell_size) / cave_cell_size;

            for (int x = 0; x < width; ++x) {
                const int nx = x / cave_cell_size;
                const double tx = static_cast<double>(x % cave_cell_size) / cave_cell_size;
                const long long world_x = chunk_base_x + static_cast<long long>(x) * scalar;
                const long long world_z = chunk_base_z + static_cast<long long>(z) * scalar;

                // Preserve your x == 0 || z == 0 axis rule
                const double surface_height =
                    (world_x == 0 || world_z == 0) ? 0.0 : std::floor(height_grid[static_cast<size_t>(z) * width + x]);

                for (int y = 0; y < width; ++y) {
                    const int ny = y / cave_cell_size;
                    const double ty = static_cast<double>(y % cave_cell_size) / cave_cell_size;
                    const long long world_y = chunk_base_y + static_cast<long long>(y) * scalar;

                    // Trilinear interpolation of the surrounding noise cells.
                    const double x00 = lerp(sample_cave(nx, ny, nz), sample_cave(nx + 1, ny, nz), tx);
                    const double x10 = lerp(sample_cave(nx, ny + 1, nz), sample_cave(nx + 1, ny + 1, nz), tx);
                    const double x01 = lerp(sample_cave(nx, ny, nz + 1), sample_cave(nx + 1, ny, nz + 1), tx);
                    const double x11 = lerp(sample_cave(nx, ny + 1, nz + 1), sample_cave(nx + 1, ny + 1, nz + 1), tx);
                    const double y0 = lerp(x00, x10, ty);
                    const double y1 = lerp(x01, x11, ty);
                    const double cave = lerp(y0, y1, tz);

                    // Positive below the height layer, negative above it. The extra half
                    // block centres the density curve on the block rather than its corner.
                    const double distance = surface_height - (static_cast<double>(world_y) + 0.5);
                    const double cave_signal = std::clamp(cave * cave_amplitude, -cave_clamp, cave_clamp);
                    result.write(x, y, z, density_curve(distance) + cave_signal > 0.0 ? test_block : air);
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

REGISTER_CLASS(WorldGenImpl, impl<WorldGen>, parent<WorldServer>);
