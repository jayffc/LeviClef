#pragma once
// Caverns above a lava sea, fortresses with a blaze spawner and bastions, the same for the same seed.
#include "Nature.hpp"

namespace sim::nether {
using nature::noise;
using nature::mix;
using nature::chance;

constexpr int Lava = 31, Deck = 64; // y of the top lava block and of the floor of the fortress
constexpr int Arm = 48;             // from its middle to the end of a bridge
constexpr int Region = 480;         // Bedrock Edition: one of the two in every square of 30 by 30 chunks,
struct Complex { bool fortress = false; int x = 0, z = 0; };

// in one of its first 26 by 26 chunks; one in three is a fortress, the others are bastions.
inline Complex complex(std::uint32_t seed, int rx, int rz) {
    const auto roll = [&](int salt, int n) { return std::min(n - 1, int(chance(seed + salt, rx, 0, rz) * n)); };
    return {roll(50, 3) == 0, rx * Region + roll(51, 26) * 16 + 8, rz * Region + roll(52, 26) * 16 + 8};
}
inline int regionOf(int x) { return (x - (x < 0 ? Region - 1 : 0)) / Region; }
inline int ground(std::uint32_t seed, int x, int z) {
    const double wide = noise(seed + 40, x / 44., 0, z / 44.), fine = noise(seed + 41, x / 11., 0, z / 11.);
    return int(std::lround(14 + 54 * wide + 6 * fine + (noise(seed + 42, x / 26., 0, z / 26.) > .6 ? 9 : 0)));
}
inline int roof(std::uint32_t seed, int x, int z) { return int(std::lround(90 + 24 * noise(seed + 43, x / 30., 0, z / 30.))); }
inline bool warped(std::uint32_t seed, int x, int z) { return noise(seed + 47, x / 60., 0, z / 60.) > .62; }

inline Game::Generator world(std::uint32_t seed) {
    return [seed](Game::Chunk& chunk, int chunkX, int chunkZ) {
        static const auto air = Game::id("air"), rock = Game::id("netherrack"), lava = Game::id("lava"), bedrock = Game::id("bedrock"),
                          sand = Game::id("soul_sand"), quartz = Game::id("quartz_ore"), gravel = Game::id("gravel"), magma = Game::id("magma"),
                          fire = Game::id("fire"), nylium = Game::id("warped_nylium"), stem = Game::id("warped_stem"), cap = Game::id("warped_wart_block"),
                          brick = Game::id("nether_brick"), fence = Game::id("nether_brick_fence"), spawner = Game::id("mob_spawner"),
                          wall = Game::id("polished_blackstone_bricks"), dark = Game::id("blackstone");
        std::vector<Complex> near;
        for (int rx = regionOf(chunkX * 16 - 64); rx <= regionOf(chunkX * 16 + 80); ++rx) for (int rz = regionOf(chunkZ * 16 - 64); rz <= regionOf(chunkZ * 16 + 80); ++rz) near.push_back(complex(seed, rx, rz));
        for (int z = 0; z < 16; ++z) for (int x = 0; x < 16; ++x) {
            const int wx = chunkX * 16 + x, wz = chunkZ * 16 + z, top = ground(seed, wx, wz), above = roof(seed, wx, wz);
            const bool pillar = noise(seed + 44, wx / 13., 0, wz / 13.) > .82, forest = warped(seed, wx, wz);
            const bool soft = noise(seed + 45, wx / 22., 0, wz / 22.) > .72;
            const auto set = [&](int y, std::uint16_t id) { Game::cell(chunk, x, y, z) = id; };
            for (int y = Game::Bottom; y < 128; ++y) {
                if (y <= 0 || y == 127) set(y, bedrock);
                else if (y > top && y < above && !pillar) set(y, y <= Lava ? lava : air);
                else if (y == top && !pillar && top > Lava) set(y, forest ? nylium : soft ? sand : top < Lava + 3 ? gravel : rock);
                else set(y, chance(seed + 46, wx, y, wz) < .008 ? quartz : y <= Lava && chance(seed + 48, wx, y, wz) < .03 ? magma : rock);
            }
            if (!pillar && top > Lava) {
                const double roll = chance(seed + 49, wx, 0, wz);
                if (!forest && !soft && roll < .003) set(top + 1, fire);
                if (forest && roll < .012) { for (int y = 1; y < 7; ++y) set(top + y, stem); set(top + 7, cap); }
            }
            for (const auto& f : near) {
            const int dx = wx - f.x, dz = wz - f.z;
            if (!f.fortress) { // Four storeys around a yard.
                const int out = std::max(std::abs(dx), std::abs(dz));
                if (out <= 22 && out >= 10) for (int y = Lava + 2; y <= Lava + 44; ++y) set(y, out >= 20 || out <= 12 ? wall : (y - Lava) % 11 == 2 ? dark : air);
                continue;
            }
            const bool alongX = std::abs(dz) <= 2 && std::abs(dx) <= Arm, alongZ = std::abs(dx) <= 2 && std::abs(dz) <= Arm;
            if (alongX || alongZ) {
                const int along = alongX ? dx : dz, side = std::abs(alongX ? dz : dx);
                for (int y = Deck + 1; y <= Deck + 5; ++y) set(y, air);
                set(Deck, brick); set(Deck - 1, brick);
                if (side == 2 && !(alongX && alongZ)) set(Deck + 1, brick);
                if ((along & 15) < 2) for (int y = Deck - 2; y > 0 && (y > top || pillar); --y) set(y, brick);
            }
            // The place of the spawner: three steps up at the end of a bridge.
            const int tx = dx - Arm - 8;
            if (std::abs(tx) <= 4 && std::abs(dz) <= 4) {
                for (int y = Deck + 4; y <= Deck + 11; ++y) set(y, air);
                for (int y = Deck; y <= Deck + 3; ++y) set(y, brick);
                if ((std::abs(tx) == 4 || std::abs(dz) == 4) && !(tx == -4 && std::abs(dz) <= 1)) set(Deck + 4, fence);
                if (!tx && !dz) set(Deck + 4, spawner);
            } else if (dx > Arm && tx < -4 && std::abs(dz) <= 1) {
                for (int y = Deck; y <= Deck + dx - Arm; ++y) set(y, brick);
                for (int y = Deck + dx - Arm + 1; y <= Deck + 9; ++y) set(y, air);
            }
            }
        }
    };
}

// What lies on the other side of the portal.
inline void beyond(Game& g, std::uint32_t seed) {
    g.elsewhere = world(seed);
    for (int rx = -6; rx < 6; ++rx) for (int rz = -6; rz < 6; ++rz) if (const auto f = complex(seed, rx, rz); f.fortress) g.spawners.push_back({{f.x + Arm + 8, Deck + 4, f.z}});
}

}
