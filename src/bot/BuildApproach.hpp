#pragma once
#include "AimController.hpp"
#include "Pathfinder.hpp"
#include "Ray18.hpp"
#include "SurvivalTasks.hpp"
#include "Terrain14.hpp"
#include "UseSafety.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace levibatone::bot::blueprint {

// Using a chest, door or similar neighbour would open it instead of building.
inline bool support(const World& world, const BlockPos& p) {
    return world.canWalkOn(p) && !interceptsFoodUse(terrain14::name(world, p));
}

inline v18::Hit view(const World& world, sdk::Vec3 eye, sdk::Vec2 rotation, float reach = 4.f) {
    const BlockPos start{int(std::floor(eye.x)), int(std::floor(eye.y)), int(std::floor(eye.z))};
    return v18::ray(eye, rotation, [&](const BlockPos& p) {
        const auto c = world.classify(p);
        return c == World::Class::Air || (p == start && c == World::Class::Passable);
    }, reach);
}

// Stops short of the real reach: at its very end the camera never settles.
inline v18::Hit look(const World& world, sdk::Vec3 eye, sdk::Vec3 point) {
    return view(world, eye, AimController::angles(eye, point), 3.9f);
}

inline constexpr int kFaces[6][4] = {{0,-1,0,1}, {1,0,0,4}, {-1,0,0,5}, {0,0,1,2}, {0,0,-1,3}, {0,1,0,0}};

// A neighbour whose face towards the target can be clicked from this eye.
inline std::optional<PlaceTask> visibleFace(const World& world, sdk::Vec3 eye, const BlockPos& target) {
    for (const auto& d : kFaces) {
        const BlockPos click{target.x + d[0], target.y + d[1], target.z + d[2]};
        if (!support(world, click)) continue;
        const auto c = sdk::blockCenter(click);
        const auto hit = look(world, eye, {c.x - .46f * d[0], c.y - .46f * d[1], c.z - .46f * d[2]});
        if (hit.valid && hit.pos == click && hit.face == d[3])
            return PlaceTask{target, click, static_cast<std::uint8_t>(d[3])};
    }
    return {};
}

inline bool visibleBlock(const World& world, sdk::Vec3 eye, const BlockPos& target) {
    const auto c = sdk::blockCenter(target);
    if (const auto part = terrain14::partial(terrain14::name(world, target))) {
        const auto hit = look(world, eye, {c.x, target.y + part->height, c.z});
        return hit.valid && hit.pos == target;
    }
    for (const auto& d : kFaces) {
        const auto hit = look(world, eye, {c.x + .3f * d[0], c.y + .3f * d[1], c.z + .3f * d[2]});
        if (hit.valid && hit.pos == target) return true;
    }
    return false;
}

inline constexpr int kMaxRaise = 10; // blocks the player climbs on to reach a cell

// Whether the work can be done from above `feet`, after putting `raise` blocks
// there. `reserved` cells belong to the plan and take no scaffold.
inline bool reaches(const World& world, const BlockPos& target, const BlockPos& feet, bool breaking, int raise, const auto& reserved) {
    const sdk::Vec3 eye{feet.x + .5f, feet.y + raise + 1.62f, feet.z + .5f};
    const auto c = sdk::blockCenter(target);
    if (std::hypot(c.x - eye.x, c.y - eye.y, c.z - eye.z) > 4.9f) return false;
    const BlockPos floor{feet.x, feet.y - 1, feet.z};
    if (floor == target || !world.canWalkOn(floor)) return false;
    for (int y = 0; y < raise + 2; ++y) {
        const BlockPos p{feet.x, feet.y + y, feet.z};
        if (p == target || !world.canWalkThrough(p) || terrain14::hazard(world, p)) return false;
        if (y < raise && (world.classify(p) != World::Class::Air || reserved(p))) return false;
    }
    return breaking ? visibleBlock(world, eye, target) : visibleFace(world, eye, target).has_value();
}

// Close by and with the eyes above the layer, where one climb serves many cells.
inline bool overlooks(const BlockPos& target, const BlockPos& feet, int raise) {
    return feet.y + raise >= target.y - 1 && std::max(std::abs(feet.x - target.x), std::abs(feet.z - target.z)) <= 2;
}

// All places around the target to work from. An empty result means that no
// route could help right now.
inline std::vector<BlockPos> spots(const World& world, const BlockPos& target, bool breaking, int raise, bool overlooking, const auto& reserved) {
    std::vector<BlockPos> result;
    for (int dy = -5; dy <= 3; ++dy) for (int dx = -3; dx <= 3; ++dx) for (int dz = -3; dz <= 3; ++dz) {
        const BlockPos p{target.x + dx, target.y + dy - raise, target.z + dz};
        if (overlooking && !overlooks(target, p, raise)) continue;
        if (reaches(world, target, p, breaking, raise, reserved)) result.push_back(p);
    }
    return result;
}

// Something to climb on that comes back when it is dug up again, or that may stay there.
inline std::string scaffoldItem(const v12::Stock& stock, int blocks, bool leave = false) {
    const bool pickaxe = std::any_of(stock.begin(), stock.end(), [](const auto& s) { return s.second > 0 && v12::tier(s.first, "pickaxe") > 0; });
    for (const char* id : {"dirt", "netherrack", "cobblestone", "cobbled_deepslate", "blackstone", "andesite", "diorite", "granite", "tuff"})
        if (v12::quantity(stock, id) >= blocks && (pickaxe || leave || std::string_view(id) == "dirt")) return id;
    for (const auto& [id, count] : stock) if (count >= blocks && v12::woodPlanks(id)) return id;
    return {};
}

// Layer by layer from the bottom.
inline bool lower(const BlockPos& a, const BlockPos& b) {
    return a.y != b.y ? a.y < b.y : a.x != b.x ? a.x < b.x : a.z < b.z;
}

inline bool isAir(std::string_view id) { return id == "air" || id == "cave_air" || id == "void_air"; }

// The finished building, kept beside the list of cells that are still open.
class Plan {
public:
    void clear() { *this = {}; }
    void add(const BlockPos& pos, std::string_view id) {
        const auto [entry, isNew] = index.try_emplace(std::string(id), static_cast<std::uint32_t>(ids.size()));
        if (isNew) ids.push_back(entry->first);
        cells.push_back({pos, entry->second});
    }
    void sort() { std::stable_sort(cells.begin(), cells.end(), [](const Cell& a, const Cell& b) { return lower(a.pos, b.pos); }); }
    // What belongs there, or nothing outside of the plan.
    std::string_view at(const BlockPos& pos) const {
        const auto cell = std::lower_bound(cells.begin(), cells.end(), pos, [](const Cell& c, const BlockPos& p) { return lower(c.pos, p); });
        return cell != cells.end() && cell->pos == pos ? std::string_view(ids[cell->id]) : std::string_view{};
    }
    bool solid(const BlockPos& pos) const { const auto id = at(pos); return !id.empty() && !isAir(id); }
    void each(const auto& visit) const { for (const Cell& cell : cells) visit(cell.pos, std::string_view(ids[cell.id])); }
private:
    struct Cell { BlockPos pos; std::uint32_t id; };
    std::vector<Cell> cells;
    std::vector<std::string> ids;
    std::map<std::string, std::uint32_t, std::less<>> index;
};

// Plants and leaves around a cell that has no place to work from, and the ground
// right above it. Without them there is a view of it, and room for a scaffold.
inline std::vector<BlockPos> coverAround(const World& world, const BlockPos& target, const auto& skip) {
    std::vector<BlockPos> result;
    for (int r = 1; r <= 2 && result.empty(); ++r)
        for (int dy = r + 1; dy >= -r; --dy) for (int dx = -r; dx <= r; ++dx) for (int dz = -r; dz <= r; ++dz) {
            const BlockPos p{target.x + dx, target.y + dy, target.z + dz};
            const auto id = terrain14::name(world, p);
            const bool covers = !dx && !dz && dy > 0 && terrain14::natural(id) && !terrain14::building(id);
            if (p != target && (covers || terrain14::leaves(id) || (r == 1 && terrain14::disposable(id))) && !skip(p)) result.push_back(p);
        }
    return result;
}

// Cells that could not be done yet are tried again once other blocks exist.
// Every extra pass needs a verified placement in the previous one, so it ends.
template <class Cell>
class Passes {
public:
    enum class Next { Again, WaitForMaterial, Done };
    void clear() { *this = {}; }
    void defer(const Cell& cell) { later.push_back(cell); }
    void deferMissing(const Cell& cell, const std::string& item) { later.push_back(cell); ++missing[item]; }
    void deferScaffold(const Cell& cell, int blocks) { later.push_back(cell); climb = climb ? std::min(climb, blocks) : blocks; }
    void placed() { progress = true; }
    std::size_t pending() const { return later.size(); }
    const std::map<std::string, int>& lacking() const { return missing; }
    int scaffold() const { return climb; } // blocks to climb on that would help, or 0
    Next finished() const {
        if (later.empty()) return Next::Done;
        if (progress) return Next::Again;
        return missing.empty() && !climb ? Next::Done : Next::WaitForMaterial;
    }
    std::vector<Cell> take() {
        auto cells = std::move(later);
        clear();
        return cells;
    }
private:
    std::vector<Cell> later;
    std::map<std::string, int> missing;
    int climb = 0;
    bool progress = false;
};
}
