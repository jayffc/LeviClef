#pragma once
// Caverns above a lava sea and a fortress with a blaze spawner, the same for the same seed.
#include "Nature.hpp"

namespace sim::nether {
using nature::noise;
using nature::mix;
using nature::chance;

constexpr int Lava = 31, Deck = 64; // y of the top lava block and of the floor of the fortress
constexpr int Arm = 48;             // from its middle to the end of a bridge
struct Fortress { int x = 0, z = 0; };

// 60 to 140 blocks from where the portal of a world near the origin comes out.
inline Fortress fortress(std::uint32_t seed) {
    const double angle = chance(seed + 50, 0, 0, 0) * 6.2832, away = 60 + 80 * chance(seed + 51, 0, 0, 0);
    return {int(std::cos(angle) * away), int(std::sin(angle) * away)};
}
inline int ground(std::uint32_t seed, int x, int z) {
    const double wide = noise(seed + 40, x / 44., 0, z / 44.), fine = noise(seed + 41, x / 11., 0, z / 11.);
    return int(std::lround(14 + 54 * wide + 6 * fine + (noise(seed + 42, x / 26., 0, z / 26.) > .6 ? 9 : 0)));
}
inline int roof(std::uint32_t seed, int x, int z) { return int(std::lround(90 + 24 * noise(seed + 43, x / 30., 0, z / 30.))); }
inline bool warped(std::uint32_t seed, int x, int z) { return noise(seed + 47, x / 60., 0, z / 60.) > .62; }

inline Game::Generator world(std::uint32_t seed) {
    return [seed, f = fortress(seed)](Game::Chunk& chunk, int chunkX, int chunkZ) {
        static const auto air = Game::id("air"), rock = Game::id("netherrack"), lava = Game::id("lava"), bedrock = Game::id("bedrock"),
                          sand = Game::id("soul_sand"), quartz = Game::id("quartz_ore"), gravel = Game::id("gravel"), magma = Game::id("magma"),
                          fire = Game::id("fire"), nylium = Game::id("warped_nylium"), stem = Game::id("warped_stem"), cap = Game::id("warped_wart_block"),
                          brick = Game::id("nether_brick"), fence = Game::id("nether_brick_fence"), spawner = Game::id("mob_spawner");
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
            const int dx = wx - f.x, dz = wz - f.z;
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
    };
}

// What lies on the other side of the portal.
inline void beyond(Game& g, std::uint32_t seed) {
    const auto f = fortress(seed);
    g.elsewhere = world(seed);
    g.spawners.push_back({{f.x + Arm + 8, Deck + 4, f.z}});
}

}
