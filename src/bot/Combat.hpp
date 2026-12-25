#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>
#include "Terrain14.hpp"
#include "World.hpp"

namespace levibatone::bot::combat {

// Actor types and categories, numbered as in HuntTargets.hpp.
constexpr int kMonsters = 0xB00, kSkeletons = 0x110B00, kPiglin = 2939;
// These only fight back, and hitting one turns its whole group hostile.
constexpr std::array kPeaceful{2854 /* enderman */, 68388 /* zombified piglin */};

constexpr float kReach = 3.f;     // from the eyes to the body of a monster
constexpr float kPersonal = 2.4f; // closer than this it can hit as well
constexpr int kSwing = 10;        // a monster just hit cannot be hurt for half a second

struct Threat {
    sdk::Vec3 aim;   // a visible point of its body
    float range = 0; // from the eyes to that point
    float flat = 0;  // horizontally between both bodies
    bool shoots = false;
};

// Whether to stop for it. A traveller outruns what is not in the way.
inline bool worthStopping(const Threat& t, const sdk::Vec3& me, bool travelling, const std::optional<sdk::Vec3>& ahead) {
    if (!travelling) return t.shoots || t.flat <= 6.f;
    if (t.flat <= 1.6f) return true;
    if (!ahead || t.flat > 5.f) return false;
    const float dx = ahead->x - me.x, dz = ahead->z - me.z, n = std::hypot(dx, dz);
    return n > .01f && ((t.aim.x - me.x) * dx + (t.aim.z - me.z) * dz) / n > .7f * t.flat;
}

inline bool standable(const World& world, const BlockPos& p) {
    return world.canWalkThrough(p) && world.canWalkThrough({p.x, p.y + 1, p.z}) && world.canWalkOn({p.x, p.y - 1, p.z}) &&
           !terrain14::hazard(world, p) && !terrain14::hazard(world, {p.x, p.y + 1, p.z}) && !terrain14::hazard(world, {p.x, p.y - 1, p.z});
}

struct Step { BlockPos cell; bool jump = false; };
// The neighbouring cell that leads away from `threat`, or towards it.
inline std::optional<Step> step(const World& world, const BlockPos& here, const sdk::Vec3& threat, bool away) {
    std::optional<Step> best;
    float bestScore = .3f; // a step that gains less is not worth it
    const auto distance = [&](const BlockPos& p) { return std::hypot(p.x + .5f - threat.x, p.z + .5f - threat.z); };
    const auto passable = [&](int x, int y, int z) {
        return world.canWalkThrough({x, y, z}) && world.canWalkThrough({x, y + 1, z});
    };
    for (int dx = -1; dx <= 1; ++dx) for (int dz = -1; dz <= 1; ++dz) {
        if (!dx && !dz) continue;
        if (dx && dz && !(passable(here.x + dx, here.y, here.z) && passable(here.x, here.y, here.z + dz))) continue;
        for (int dy : {0, -1, 1}) {
            const BlockPos p{here.x + dx, here.y + dy, here.z + dz};
            if (!standable(world, p)) continue;
            if (dy < 0 && !passable(p.x, here.y, p.z)) continue;
            if (dy > 0 && (away || !world.canWalkThrough({here.x, here.y + 2, here.z}))) continue;
            const float gain = (distance(p) - distance(here)) * (away ? 1.f : -1.f);
            if (gain > bestScore) { bestScore = gain; best = Step{p, dy > 0}; }
            break;
        }
    }
    return best;
}

}
