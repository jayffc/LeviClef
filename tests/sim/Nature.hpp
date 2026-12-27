#pragma once
// Hills, lakes, trees, caves and ore veins, the same for the same seed.
#include <algorithm>
#include <cmath>
#include "Game.hpp"

namespace sim::nature {

inline std::uint32_t mix(std::uint32_t seed, int x, int y, int z) {
    std::uint32_t h = seed * 374761393u + std::uint32_t(x) * 668265263u + std::uint32_t(y) * 2246822519u + std::uint32_t(z) * 3266489917u;
    h = (h ^ (h >> 15)) * 2246822519u;
    h = (h ^ (h >> 13)) * 3266489917u;
    return h ^ (h >> 16);
}
inline double chance(std::uint32_t seed, int x, int y, int z) { return mix(seed, x, y, z) / 4294967296.; }

// Smooth noise in [0, 1].
inline double noise(std::uint32_t seed, double x, double y, double z) {
    const int cx = int(std::floor(x)), cy = int(std::floor(y)), cz = int(std::floor(z));
    const auto ease = [](double t) { return t * t * (3 - 2 * t); };
    const double fx = ease(x - cx), fy = ease(y - cy), fz = ease(z - cz);
    double sum = 0;
    for (int i = 0; i < 8; ++i)
        sum += chance(seed, cx + (i & 1), cy + (i >> 1 & 1), cz + (i >> 2)) *
               ((i & 1) ? fx : 1 - fx) * ((i >> 1 & 1) ? fy : 1 - fy) * ((i >> 2) ? fz : 1 - fz);
    return sum;
}

inline int ground(std::uint32_t seed, int x, int z) {
    const double wide = noise(seed, x / 48., 0, z / 48.), fine = noise(seed + 1, x / 13., 0, z / 13.);
    return int(std::lround(56 + 30 * wide * wide + 7 * fine)); // y of the top solid block
}
inline bool cave(std::uint32_t seed, int x, int y, int z) {
    const double a = noise(seed + 2, x / 17., y / 11., z / 17.), b = noise(seed + 3, x / 17., y / 11., z / 17.);
    return std::abs(a - .5) < .055 && std::abs(b - .5) < .055;
}

constexpr int Sea = 62;

inline Game::Generator world(std::uint32_t seed) {
    return [seed](Game::Chunk& chunk, int chunkX, int chunkZ) {
        const auto set = [&](int x, int y, int z, const std::string& name) {
            if (x >= 0 && x < 16 && z >= 0 && z < 16 && y >= Game::Bottom && y < Game::Top) Game::cell(chunk, x, y, z) = Game::id(name);
        };
        static const auto air = Game::id("air"), stone = Game::id("stone"), deep = Game::id("deepslate"), dirt = Game::id("dirt"),
                          grass = Game::id("grass_block"), sand = Game::id("sand"), water = Game::id("water"), rock = Game::id("bedrock");
        int tops[16][16];
        for (int z = 0; z < 16; ++z) for (int x = 0; x < 16; ++x) {
            const int wx = chunkX * 16 + x, wz = chunkZ * 16 + z, top = tops[z][x] = ground(seed, wx, wz);
            const bool beach = top <= Sea + 1;
            for (int y = Game::Bottom; y <= std::max(top, Sea); ++y) {
                auto& c = Game::cell(chunk, x, y, z);
                if (y == Game::Bottom) c = rock;
                else if (y > top) c = water;
                else if (y == top) c = beach ? sand : grass;
                else if (y > top - 4) c = beach ? sand : dirt;
                else c = y < 0 ? deep : stone;
                // Caves stay clear of lake beds and may open on dry slopes.
                if (y > Game::Bottom && y <= top && !(beach && y > top - 6) && cave(seed, wx, y, wz)) c = y < -54 ? Game::id("lava") : air;
            }
        }
        struct Vein { const char* ore; int count, low, high, size; };
        for (const Vein& v : {Vein{"granite", 4, 0, 60, 30}, {"gravel", 3, -40, 60, 24}, {"coal_ore", 14, 0, 100, 10}, {"iron_ore", 10, -50, 60, 7},
                              {"copper_ore", 8, 0, 80, 8}, {"gold_ore", 4, -60, 30, 7}, {"redstone_ore", 6, -60, 12, 7},
                              {"lapis_ore", 2, -40, 40, 6}, {"diamond_ore", 5, -60, 10, 6}})
            for (int i = 0; i < v.count; ++i) {
                const auto roll = [&](int salt) { return mix(seed + 77 + salt, chunkX * 31 + v.ore[0] * 7 + v.ore[1], i, chunkZ); };
                int x = roll(0) % 16, z = roll(1) % 16, y = v.low + int(roll(2) % unsigned(v.high - v.low));
                for (int n = 0; n < v.size; ++n) {
                    if (x >= 0 && x < 16 && z >= 0 && z < 16 && y > Game::Bottom) {
                        auto& c = Game::cell(chunk, x, y, z);
                        if (c == stone) c = Game::id(v.ore);
                        else if (c == deep) c = Game::id(std::string_view(v.ore).ends_with("_ore") ? "deepslate_" + std::string(v.ore) : "tuff");
                    }
                    const auto turn = roll(3 + n);
                    (turn % 3 == 0 ? x : turn % 3 == 1 ? y : z) += turn & 8 ? 1 : -1;
                }
            }
        for (int i = 0; i < 6; ++i) {
            const auto roll = mix(seed + 500, chunkX, i, chunkZ);
            const int x = 2 + roll % 12, z = 2 + roll / 16 % 12, top = tops[z][x], height = 4 + roll / 256 % 3;
            if (Game::cell(chunk, x, top, z) != grass || Game::cell(chunk, x, top + 1, z) != air) continue;
            const std::string kind = roll & 0x10000 ? "oak" : "birch";
            for (int y = top + height - 2; y <= top + height + 1; ++y) for (int dx = -2; dx <= 2; ++dx) for (int dz = -2; dz <= 2; ++dz)
                if (std::abs(dx) + std::abs(dz) < (y > top + height - 1 ? 3 : 4) && Game::cell(chunk, x + dx, y, z + dz) == air)
                    set(x + dx, y, z + dz, kind + "_leaves");
            for (int y = top + 1; y <= top + height; ++y) set(x, y, z, kind + "_log");
            set(x, top, z, "dirt");
        }
        for (int i = 0; i < 40; ++i) {
            const auto roll = mix(seed + 600, chunkX, i, chunkZ);
            const int x = roll % 16, z = roll / 16 % 16, top = tops[z][x];
            if (Game::cell(chunk, x, top, z) == grass && Game::cell(chunk, x, top + 1, z) == air)
                set(x, top + 1, z, roll & 0x1000 ? "short_grass" : roll & 0x2000 ? "poppy" : "fern");
        }
    };
}

// Herds graze on about every seventh piece of land.
inline void herds(Game& g, std::uint32_t seed, int chunkX, int chunkZ, bool scarce = false) {
    if (scarce && chance(seed + 902, chunkX, 0, chunkZ) < .04) // Melons, as in a jungle.
        for (int i = 0; i < 4; ++i) {
            const int x = chunkX * 16 + 4 + int(mix(seed + 903, chunkX, i, chunkZ) % 8), z = chunkZ * 16 + 4 + int(mix(seed + 904, chunkX, i, chunkZ) % 8), top = ground(seed, x, z);
            if (g.at({x, top, z}) == "grass_block" && top > Sea) g.put({x, top + 1, z}, "melon_block");
        }
    if (chance(seed + 900, chunkX, 0, chunkZ) > (scarce ? .02 : .14)) return;
    const auto roll = mix(seed + 901, chunkX, 0, chunkZ);
    const int type = roll % 4 == 0 ? Cow : roll % 4 == 1 ? Pig : roll % 4 == 2 ? Sheep : Chicken;
    for (int i = 0; i < 4; ++i) {
        const int x = chunkX * 16 + 5 + i % 2 * 4, z = chunkZ * 16 + 5 + i / 2 * 4, top = ground(seed, x, z);
        if (g.at({x, top, z}) == "grass_block" && top > Sea) g.spawn(type, {x + .5, top + 1., z + .5}, type == Chicken ? 4 : type == Sheep ? 8 : 10);
    }
}

// Starts the player on dry ground near the origin.
inline void enter(Game& g, std::uint32_t seed, bool life = false, bool scarce = false) {
    g.generate = world(seed);
    if (life) { g.monsters = true; g.populate = [seed, scarce](Game& game, int x, int z) { herds(game, seed, x, z, scarce); }; }
    for (int r = 0; r < 400; ++r) {
        const int x = int(mix(seed, r, 1, 0) % (20 + r)) - (20 + r) / 2, z = int(mix(seed, r, 2, 0) % (20 + r)) - (20 + r) / 2;
        const int top = ground(seed, x, z);
        if (top <= Sea + 1 || g.at({x, top, z}) != "grass_block" || g.at({x, top + 1, z}) != "air" || g.at({x, top + 2, z}) != "air") continue;
        g.place(x + .5, top + 1, z + .5);
        return;
    }
}

}
