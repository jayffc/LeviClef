#pragma once
#include <algorithm>
#include <optional>
#include <queue>
#include <unordered_map>
#include "FoodSearch.hpp"
#include "Terrain14.hpp"

namespace levibatone::bot::liquid {

inline bool lava(const World& world, const BlockPos& p) {
    const auto name = terrain14::name(world, p);
    return name == "lava" || name == "flowing_lava";
}
inline bool wet(const World& world, const BlockPos& p) {
    return world.classify(p) == World::Class::Liquid || lava(world, p);
}
inline bool dry(const World& world, const BlockPos& p) {
    const auto c = world.classify(p);
    return c == World::Class::Air || c == World::Class::Passable;
}
// Somewhere ordinary walking can continue from.
inline bool shore(const World& world, const BlockPos& p) {
    return (dry(world, p) || shallowWater(world, p)) && dry(world, {p.x, p.y + 1, p.z}) &&
           world.canWalkOn({p.x, p.y - 1, p.z});
}

struct Swim {
    BlockPos next;   // neighbouring cell on the shortest way out
    BlockPos towards; // column to swim to meanwhile
};
// The shortest swim from `from` to a shore. Lava is only crossed when the
// player is already in it.
inline std::optional<Swim> nextStep(const World& world, const BlockPos& from, int maxCells = 2048) {
    const bool burning = lava(world, from) || lava(world, {from.x, from.y + 1, from.z});
    const auto swimmable = [&](const BlockPos& p) {
        if (lava(world, p)) return burning;
        if (world.classify(p) == World::Class::Liquid) return true;
        // Floating at the surface: feet in air directly above the liquid.
        return dry(world, p) && wet(world, {p.x, p.y - 1, p.z});
    };
    const auto key = [&](const BlockPos& p) {
        return (p.x - from.x + 64) | (p.y - from.y + 64) << 8 | (p.z - from.z + 64) << 16;
    };
    struct Visit { BlockPos cell; Swim way; int depth; };
    std::queue<Visit> open;
    std::unordered_map<int, bool> seen{{key(from), true}};
    open.push({from, {from, from}, 0});
    for (int visited = 0; !open.empty() && visited < maxCells; ++visited) {
        const auto [cell, way, depth] = open.front();
        open.pop();
        for (const auto& d : {BlockPos{0,1,0}, {1,0,0}, {-1,0,0}, {0,0,1}, {0,0,-1}, {0,-1,0}}) {
            const BlockPos p{cell.x + d.x, cell.y + d.y, cell.z + d.z};
            if (std::max({std::abs(p.x - from.x), std::abs(p.y - from.y), std::abs(p.z - from.z)}) > 24) continue;
            if (!seen.emplace(key(p), true).second) continue;
            Swim step = way;
            if (depth == 0) step.next = step.towards = p;
            // A swimmer bobs between two cells at the surface. Steering only
            // after the upper one is reached would never get anywhere.
            else if (depth == 1 && way.towards.x == from.x && way.towards.z == from.z) step.towards = p;
            if (d.y == 0 && shore(world, p)) return step;
            if (swimmable(p)) open.push({p, step, depth + 1});
        }
    }
    return {};
}

}
