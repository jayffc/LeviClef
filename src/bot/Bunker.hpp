#pragma once
// A closed shelter of two cells in a row: walls two high, a roof, and on the
// enemy's side two blocks that open and close: a window at eye height and a slot
// at the feet. Whoever stands in front of the slot can be struck there and sees
// nobody. The block above the window keeps anything from flying in and carries
// the roof. With the player in the cell at the back a spawner in front can be out
// of range, and at work with the player in the other one.
#include "Terrain14.hpp"
#include "World.hpp"

namespace levibatone::bot::bunker {

inline constexpr BlockPos kSides[] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}}; // side ^ 1 is the opposite one
struct Plan { BlockPos cell; int window = 0; };                                       // the cell in front, and the side of the window

inline BlockPos beside(const BlockPos& cell, int side, int height = 0) {
    return {cell.x + kSides[side].x, cell.y + height, cell.z + kSides[side].z};
}
inline BlockPos wall(const Plan& b, int side, int height) { return beside(b.cell, side, height); }
// Where the player stands to build it, and to rest.
inline BlockPos rear(const Plan& b) { return beside(b.cell, b.window ^ 1); }
inline int towards(const BlockPos& from, const BlockPos& to) {
    const int dx = to.x - from.x, dz = to.z - from.z;
    return std::abs(dx) >= std::abs(dz) ? (dx > 0 ? 0 : 1) : (dz > 0 ? 2 : 3);
}
// The first of its walls, the side with the window aside, that is not as `wanted`.
template <class Wanted> std::optional<BlockPos> wallNot(const Plan& b, Wanted&& wanted) {
    const auto back = rear(b);
    for (int h = 0; h < 2; ++h) for (const bool behind : {false, true}) for (int i = 0; i < 4; ++i) {
        if (i == b.window || (!behind && i == (b.window ^ 1))) continue; // the way from one cell to the other
        if (const auto p = beside(behind ? back : b.cell, i, h); !wanted(p)) return p;
    }
    return std::nullopt;
}

// Climb: onto a block inside, from where the one above the window can be put up.
enum class Job { None, Place, Dig, Climb, Quench };
struct Step { Job job = Job::None; BlockPos at{}; };
// Closed, with the window or the slot open, open to walk out there, or at the back.
enum class Front { Shut, Window, Slot, Open, Back };

// What to do next, from what stands there now.
inline Step next(const World& world, const Plan& b, bool raised, Front front) {
    const auto stands = [&](const BlockPos& p) { return world.canWalkOn(p); };
    const auto fill = [&](const BlockPos& p) { return Step{terrain14::burning(world, p) ? Job::Quench : Job::Place, p}; };
    const auto back = rear(b), sill = wall(b, b.window, 0), shutter = wall(b, b.window, 1), lintel = wall(b, b.window, 2);
    const BlockPos top{b.cell.x, b.cell.y + 2, b.cell.z}, over{back.x, back.y + 2, back.z};
    if (raised) return !stands(shutter) ? fill(shutter) : !stands(lintel) ? fill(lintel) : !stands(top) ? fill(top) : Step{Job::Dig, back};
    for (const auto& cell : {back, b.cell}) if (terrain14::burning(world, cell)) return {Job::Quench, cell};
    // This side first: nobody looks in while the rest goes up.
    const bool feet = front == Front::Slot || front == Front::Open, eyes = front == Front::Window || front == Front::Open;
    if (!feet && !stands(sill)) return fill(sill);
    if (!eyes && !stands(shutter)) return fill(stands(sill) || stands(lintel) ? shutter : sill);
    const auto low = beside(back, b.window ^ 1), high = beside(back, b.window ^ 1, 1);
    if (const auto gap = wallNot(b, [&](const BlockPos& p) { return stands(p) || (front == Front::Back && (p == low || p == high)); })) return fill(*gap);
    if (!stands(top)) return stands(lintel) ? fill(top) : stands(over) ? Step{Job::Dig, over} : Step{Job::Climb, back};
    if (!stands(over)) return fill(over);
    if (eyes && stands(shutter)) return {Job::Dig, shutter};
    if (feet && stands(sill)) return {Job::Dig, sill};
    if (front == Front::Back) for (const auto& p : {high, low}) if (stands(p)) return {Job::Dig, p};
    // Nobody steps out into a fire.
    if (front == Front::Open) for (const auto& p : {sill, shutter, beside(sill, b.window)}) if (terrain14::burning(world, p)) return {Job::Quench, p};
    if (front == Front::Back) for (const auto& p : {low, high, beside(low, b.window ^ 1)}) if (terrain14::burning(world, p)) return {Job::Quench, p};
    return {};
}

// Lower than a full block: from there neither the eyes nor the feet are where they are expected.
inline bool sunk(std::string_view floor) {
    return floor == "soul_sand" || floor == "mud" || floor == "farmland" || floor.ends_with("_path") || floor.ends_with("slab") || floor.ends_with("stairs");
}
// Whether one can be put up there. With `yard` the ground in front of the
// window has to be level, so that what drops there can be picked up.
inline bool fits(const World& world, const Plan& b, bool yard) {
    const auto stands = [&](const BlockPos& p) { return world.canWalkOn(p); };
    const auto air = [&](const BlockPos& p) { return world.classify(p) == World::Class::Air; };
    const auto back = rear(b);
    for (const auto& cell : {b.cell, back})
        if (!stands({cell.x, cell.y - 1, cell.z}) || sunk(terrain14::name(world, {cell.x, cell.y - 1, cell.z})) || !world.canWalkThrough(cell) || !world.canWalkThrough({cell.x, cell.y + 1, cell.z})) return false;
    const auto possible = [&](const BlockPos& p) {
        return stands(p) || (air(p) && (p.y > b.cell.y || stands({p.x, p.y - 1, p.z})));
    };
    if (wallNot(b, possible) || !possible(wall(b, b.window, 0)) || !possible(wall(b, b.window, 1))) return false;
    const BlockPos top{b.cell.x, b.cell.y + 2, b.cell.z}, over{back.x, back.y + 2, back.z}, lintel = wall(b, b.window, 2);
    if (stands(top) ? !stands(lintel) : !air(top) || !(stands(lintel) || air(lintel))) return false;
    if (!stands(over) ? !air(over) : !stands(top)) return false; // The roof goes up from a step in the rear cell.
    for (int n = 1; n <= 3; ++n) {
        const BlockPos p{b.cell.x + n * kSides[b.window].x, b.cell.y, b.cell.z + n * kSides[b.window].z};
        if (!air({p.x, p.y + 1, p.z})) return false;
        if (yard && (!air(p) || !stands({p.x, p.y - 1, p.z}))) return false;
    }
    return true;
}

}
