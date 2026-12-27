#pragma once
#include <algorithm>
#include <cmath>
#include <optional>
#include "Pathfinder.hpp"
#include "World.hpp"

// A route goes from cell to cell. Over open ground the player runs in a straight
// line to the farthest cell of it in reach, up and down single steps as well.
namespace levibatone::bot::stride {

inline constexpr std::size_t kMoves = 16;  // of the route looked ahead
inline constexpr float kBody = .36f;       // half as wide as the player, and a little room
inline constexpr float kTight = .31f;      // to go on with a line that has been begun
inline constexpr float kRunUp = 1.6f;      // a jump at full speed begins that far before the step

inline int cell(float v) { return static_cast<int>(std::floor(v)); }
inline bool open(World::Class c) { return c == World::Class::Air || c == World::Class::Passable; }

// On the level, one up or one down, with nothing else to do on the way.
inline bool plain(const BlockPos& from, const PathEdge& e) {
    if (!e.toBreak.empty() || !e.toPlace.empty() || e.sneak || e.enterPortal || e.water != PathEdge::Water::None ||
        std::abs(e.dest.x - from.x) > 1 || std::abs(e.dest.z - from.z) > 1) return false;
    const int rise = e.dest.y - from.y;
    switch (e.kind) {
    case PathEdge::Kind::Walk:
    case PathEdge::Kind::Diagonal: return !e.jump && rise == 0;
    case PathEdge::Kind::Ascend: return e.jump && rise == 1;
    case PathEdge::Kind::Descend: return rise == -1 && e.dest != BlockPos{from.x, e.dest.y, from.z};
    default: return false;
    }
}

// The height of the ground under the body, at most three blocks down.
inline std::optional<int> ground(const World& world, const sdk::Vec3& pos) {
    const int top = cell(pos.y + .01f);
    for (int y = top; y >= top - 3; --y)
        for (const float dx : {-.29f, .29f}) for (const float dz : {-.29f, .29f})
            if (world.canWalkOn({cell(pos.x + dx), y - 1, cell(pos.z + dz)})) return y;
    return {};
}

struct Line {
    float length = 0;  // to the middle of the cell
    float step = -1;   // how far the player can go before the first step up, negative without one
    float runUp = 0;   // of that, at the end, with room above the head to jump
    int ups = 0;
};

// Something that hurts right beside the place, or a fall that does.
inline bool perilous(const World& world, const BlockPos& p) {
    for (int dx = -1; dx <= 1; ++dx) for (int dz = -1; dz <= 1; ++dz) {
        for (int y = p.y - 1; y <= p.y + 1; ++y)
            if (world.classify({p.x + dx, y, p.z + dz}) == World::Class::Dangerous) return true;
        bool deep = true;
        for (int down = 0; down <= 4 && deep; ++down) {
            const auto c = world.classify({p.x + dx, p.y - down, p.z + dz});
            if (c == World::Class::Dangerous || c == World::Class::Unknown) return true;
            deep = open(c);
        }
        if (deep) return true;
    }
    return false;
}

// The straight line from here to the middle of a cell, as wide as `half` to both
// sides, or nothing if it is not free. `level` is the height the player stands at.
inline std::optional<Line> sweep(const World& world, const sdk::Vec3& from, int level, const BlockPos& to, int maxUps, float half = kBody) {
    const float dx = to.x + .5f - from.x, dz = to.z + .5f - from.z;
    Line line;
    line.length = std::hypot(dx, dz);
    const int samples = std::max(1, static_cast<int>(std::ceil(line.length / .2f)));
    float low = -9; // where something last hung too low for a jump
    std::optional<BlockPos> middle;
    BlockPos corner{}, opposite{};
    for (int i = 0; i <= samples; ++i) {
        const float t = static_cast<float>(i) / samples, at = line.length * t;
        const float x = from.x + dx * t, z = from.z + dz * t, w = std::min(half, .295f + at * .1f);
        const BlockPos a{cell(x - w), level, cell(z - w)}, b{cell(x + w), level, cell(z + w)};
        if (i && a == corner && b == opposite) continue;
        int stand = level - 1;
        for (int cx = a.x; cx <= b.x; ++cx) for (int cz = a.z; cz <= b.z; ++cz) {
            const auto feet = world.classify({cx, level, cz});
            const bool above = open(world.classify({cx, level + 2, cz}));
            if (!open(world.classify({cx, level + 1, cz}))) return {};
            if (World::isSupportClass(feet)) {
                if (!above) return {};
                stand = level + 1;
                continue;
            }
            if (!open(feet)) return {};
            if (!above) low = at;
            const auto floor = world.classify({cx, level - 1, cz});
            if (World::isSupportClass(floor)) stand = std::max(stand, level);
            else if (!open(floor) || !world.canWalkOn({cx, level - 2, cz})) return {};
        }
        if (stand > level) {
            if (++line.ups > maxUps || at - low < .3f) return {};
            if (line.step < 0) { line.step = at; line.runUp = at - low; }
        }
        level = stand;
        corner = {a.x, level, a.z}; opposite = {b.x, level, b.z};
        if (const BlockPos here{cell(x), level, cell(z)}; !middle || *middle != here) {
            middle = here;
            if (perilous(world, here)) return {};
        }
    }
    if (level != to.y) return {};
    return line;
}

}
