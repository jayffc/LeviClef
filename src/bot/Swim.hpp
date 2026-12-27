#pragma once
#include <optional>
#include "FoodSearch.hpp"
#include "Pathfinder.hpp"
#include "Terrain14.hpp"
#include "World.hpp"

// Crossing deep, still water at the surface. Holding jump keeps the head above
// it and lifts the player onto a bank one block higher.
namespace levibatone::bot::swim {

inline bool open(const auto& world, const BlockPos& p) {
    const auto c = world.classify(p);
    return c == World::Class::Air || c == World::Class::Passable || c == World::Class::Climbable;
}

// The top cell of water too deep to stand in, with air above.
inline bool floats(const auto& world, const BlockPos& p) {
    if (world.classify(p) != World::Class::Liquid || world.classify({p.x, p.y + 1, p.z}) != World::Class::Air) return false;
    for (const BlockPos d : {BlockPos{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}}) {
        const auto c = world.classify({p.x + d.x, p.y, p.z + d.z});
        if (c == World::Class::Dangerous || c == World::Class::Unknown) return false;
    }
    const auto name = terrain14::name(world, p);
    return (name == "water" || name == "flowing_water") && !shallowWater(world, p);
}

// Where a swimmer in this column comes up.
inline std::optional<BlockPos> surface(const auto& world, BlockPos p, int depth = 8) {
    if (world.classify(p) == World::Class::Air) --p.y; // Bobbing above it.
    for (; depth-- > 0 && world.classify(p) == World::Class::Liquid; ++p.y)
        if (floats(world, p)) return p;
    return {};
}

inline bool clear(const auto& world, const BlockPos& from, const PathEdge& edge) {
    const BlockPos& p = edge.dest;
    if (edge.water == PathEdge::Water::Leave)
        return (open(world, p) || shallowWater(world, p)) && open(world, {p.x, p.y + 1, p.z}) &&
               world.canWalkOn({p.x, p.y - 1, p.z}) && (p.y <= from.y || open(world, {from.x, from.y + 2, from.z}));
    if (!floats(world, p)) return false;
    for (int y = p.y + 2; y <= from.y + 1; ++y) // Dropping in from a bank.
        if (!open(world, {p.x, y, p.z})) return false;
    return edge.kind != PathEdge::Kind::Diagonal ||
           (floats(world, {p.x, p.y, from.z}) && floats(world, {from.x, p.y, p.z}));
}

}
