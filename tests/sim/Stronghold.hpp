#pragma once
// The portal room of a stronghold with a passage leading to it. Eyes of Ender
// fly to the entrance hall, some way off, like the game's do.
#include "Game.hpp"

namespace sim {

// `c` is the middle of the portal, in the height of its frames. `eyes` of them are filled.
inline void buildStronghold(Game& g, BlockPos c, BlockPos hall, unsigned eyes = 0) {
    const auto at = [&](int x, int y, int z) { return BlockPos{c.x + x - 5, c.y + y - 3, c.z + z - 10}; };
    const auto box = [&](int x0, int y0, int z0, int x1, int y1, int z1, const char* n) { g.fill(at(x0, y0, z0), at(x1, y1, z1), n); };
    const auto h = [&](int dx, int dy, int dz) { return BlockPos{hall.x + dx, c.y - 3 + dy, hall.z + dz}; };
    g.fill(h(-5, 0, -5), h(5, 6, 5), "stone_bricks"); g.fill(h(-4, 1, -4), h(4, 5, 4), "air");
    // From the hall along x, then along z to the door.
    const auto passage = [&](BlockPos a, BlockPos b) {
        g.fill({std::min(a.x, b.x) - 2, a.y - 1, std::min(a.z, b.z) - 2}, {std::max(a.x, b.x) + 2, a.y + 3, std::max(a.z, b.z) + 2}, "stone_bricks");
    };
    const auto hollow = [&](BlockPos a, BlockPos b) {
        g.fill({std::min(a.x, b.x) - 1, a.y, std::min(a.z, b.z) - 1}, {std::max(a.x, b.x) + 1, a.y + 2, std::max(a.z, b.z) + 1}, "air");
    };
    const BlockPos door = at(5, 1, -2), start = h(0, 1, 0), bend{door.x, start.y, start.z};
    passage(start, bend); passage(bend, door); hollow(start, bend); hollow(bend, door);
    box(0, 0, 0, 10, 7, 15, "stone_bricks"); box(1, 1, 1, 9, 6, 14, "air");
    box(4, 1, 0, 6, 3, 0, "iron_bars"); box(5, 1, 0, 5, 2, 0, "air");
    box(1, 1, 1, 2, 1, 4, "stone_bricks"); box(8, 1, 1, 9, 1, 4, "stone_bricks"); box(1, 1, 1, 1, 1, 3, "lava"); box(9, 1, 1, 9, 1, 3, "lava");
    box(3, 1, 8, 7, 1, 12, "stone_bricks"); box(4, 1, 9, 6, 1, 11, "lava");
    box(4, 1, 5, 6, 1, 7, "stone_bricks"); box(4, 2, 6, 6, 2, 7, "stone_bricks"); box(4, 3, 7, 6, 3, 7, "stone_bricks");
    box(4, 1, 4, 6, 1, 4, "stone_brick_stairs"); box(4, 2, 5, 6, 2, 5, "stone_brick_stairs"); box(4, 3, 6, 6, 3, 6, "stone_brick_stairs");
    int n = 0;
    for (int i = 9; i <= 11; ++i) for (const int side : {3, 7}) g.put(at(side, 3, i), eyes >> n++ & 1 ? "end_portal_frame[eye]" : "end_portal_frame");
    for (int i = 4; i <= 6; ++i) for (const int side : {8, 12}) g.put(at(i, 3, side), eyes >> n++ & 1 ? "end_portal_frame[eye]" : "end_portal_frame");
    g.put(at(5, 3, 6), "mob_spawner");
    g.spawners.push_back({at(5, 3, 6), 40, Silverfish});
    g.stronghold = hall;
}

}
