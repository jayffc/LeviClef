#pragma once

#include <algorithm>
#include <cmath>
#include "FoodSearch.hpp"
#include "JumpClearance.hpp"
#include "Pathfinder.hpp"
#include "Swim.hpp"

namespace levibatone::bot {

// Movement rechecks the live world. The planner's per-search observations may
// already be obsolete by the time the player reaches this edge.
inline bool bodyCellOpen(const auto& world, const BlockPos& p, bool mayWade) {
    auto c = world.classify(p);
    if (c == World::Class::Liquid) return mayWade && shallowWater(world, p);
    return c == World::Class::Air || c == World::Class::Passable || c == World::Class::Climbable;
}

// Slabs, soul sand, chests and similar blocks are lower than one block, so the
// feet are inside their cell. Routes count the player as standing above them.
inline Vec3 standingPosition(const World& world, Vec3 feet) {
    const float cell = std::floor(feet.y);
    if (feet.y - cell > .05f &&
        world.canWalkOn({static_cast<int>(std::floor(feet.x)), static_cast<int>(cell), static_cast<int>(std::floor(feet.z))}))
        feet.y = cell + 1;
    return feet;
}

inline bool landingOpen(const World& world, const PathEdge& edge, bool mayWade) {
    const auto& p = edge.dest;
    const BlockPos head{p.x, p.y + 1, p.z};
    if (edge.water == PathEdge::Water::Swim) return swim::floats(world, p);
    if (edge.kind == PathEdge::Kind::Climb && world.classify(p) != World::Class::Climbable) return false;
    if (edge.enterPortal) {
        const auto id = terrain14::name(world, p);
        if (id == "end_portal") return bodyCellOpen(world, head, false);
        const auto above = terrain14::name(world, head);
        return (id == "portal" || id == "nether_portal") && (above == id) &&
               world.canWalkOn({p.x, p.y - 1, p.z});
    }
    return bodyCellOpen(world, p, mayWade) && bodyCellOpen(world, head, false) &&
           (world.canWalkOn({p.x, p.y - 1, p.z}) || world.classify(p) == World::Class::Climbable);
}

inline bool gapClear(const auto& world, const BlockPos& from, const BlockPos& dest) {
    const int dx = dest.x-from.x, dz = dest.z-from.z;
    const int length = std::max(std::abs(dx), std::abs(dz));
    if (length < 2 || length > 4 || (dx && dz) || dest.y != from.y) return false;
    for (int i=0; i<=length; ++i) {
        const BlockPos p{from.x+(dx/length)*i, from.y, from.z+(dz/length)*i};
        if (i>0 && i<length) {
            auto floor = world.classify({p.x, p.y-1, p.z});
            if (floor != World::Class::Air && floor != World::Class::Passable) return false;
        }
        for (int h=0; h<=2; ++h)
            if (!bodyCellOpen(world, {p.x, p.y+h, p.z}, false)) return false;
    }
    return true;
}

inline bool movementClear(const World& world, const BlockPos& from, const PathEdge& edge, bool mayWade) {
    const auto& dest = edge.dest;
    if (edge.water != PathEdge::Water::None) return swim::clear(world, from, edge);
    if (!landingOpen(world, edge, mayWade)) return false;
    if (edge.kind == PathEdge::Kind::Diagonal) {
        for (const BlockPos side : {BlockPos{dest.x, from.y, from.z}, BlockPos{from.x, from.y, dest.z}}) {
            if (!bodyCellOpen(world, side, mayWade) || !bodyCellOpen(world, {side.x, side.y + 1, side.z}, false))
                return false;
        }
    }
    // Falling sweeps the entry column all the way from the old head height.
    for (int y = dest.y + 2; y <= from.y + 1; ++y)
        if (!bodyCellOpen(world, {dest.x, y, dest.z}, false)) return false;
    if (edge.jump && edge.kind == PathEdge::Kind::Walk)
        return gapClear(world, from, dest);
    return true;
}

enum class JumpLaunch { Ready, Center, Blocked };

inline JumpLaunch jumpLaunch(const World& world, const BlockPos& from, const Vec3& pos, bool enterPortal = false) {
    // A step uses the clearance above its takeoff level. Recomputing this plane
    // from the airborne feet incorrectly demands an extra block partway through.
    const float y = static_cast<float>(from.y);
    if (jumpHeadroom(world, {pos.x, y, pos.z}, enterPortal)) return JumpLaunch::Ready;
    if (std::floor(pos.x) == from.x && std::floor(pos.z) == from.z && std::abs(pos.y-y) < .08f &&
        jumpHeadroom(world, {from.x+.5f, y, from.z+.5f}, enterPortal)) return JumpLaunch::Center;
    return JumpLaunch::Blocked;
}

inline bool reachedMovement(const Path& path, std::size_t index, const BlockPos& feet, const Vec3& pos) {
    const auto& edge = path.edges[index];
    if (edge.water == PathEdge::Water::Swim) { // Bobbing, or still coming up after dropping in.
        const auto c = sdk::blockCenter(edge.dest);
        return feet.y <= edge.dest.y && feet.y >= edge.dest.y - 3 && std::abs(pos.x - c.x) <= .4f && std::abs(pos.z - c.z) <= .4f;
    }
    if (feet != edge.dest) return false;
    const auto& from = index ? path.edges[index-1].dest : path.start;
    if ((edge.jump || from.y != edge.dest.y) && edge.kind != PathEdge::Kind::Climb && !edge.enterPortal && std::abs(pos.y-edge.dest.y) > .12f)
        return false;
    const auto center = sdk::blockCenter(edge.dest);
    if (index+1 == path.size())
        return edge.kind != PathEdge::Kind::Walk || edge.jump || std::hypot(pos.x-center.x, pos.z-center.z) <= .32f;
    const auto& next = path.edges[index+1].dest;
    if (edge.dest.x-from.x == next.x-edge.dest.x && edge.dest.z-from.z == next.z-edge.dest.z)
        return true;
    // Finish the turn inside the corner before steering toward the next cell.
    return std::abs(pos.x-center.x) <= .20f && std::abs(pos.z-center.z) <= .20f;
}

}
