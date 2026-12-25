#pragma once
#include "AimController.hpp"
#include "Pathfinder.hpp"
#include "Ray18.hpp"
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

inline v18::Hit look(const World& world, sdk::Vec3 eye, sdk::Vec3 point) {
    const BlockPos start{int(std::floor(eye.x)), int(std::floor(eye.y)), int(std::floor(eye.z))};
    return v18::ray(eye, AimController::angles(eye, point), [&](const BlockPos& p) {
        const auto c = world.classify(p);
        return c == World::Class::Air || (p == start && c == World::Class::Passable);
    });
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
    for (const auto& d : kFaces) {
        const auto hit = look(world, eye, {c.x + .3f * d[0], c.y + .3f * d[1], c.z + .3f * d[2]});
        if (hit.valid && hit.pos == target) return true;
    }
    return false;
}

// Cells near the target where the player can stand and do the work, closest to
// the player first. An empty result means that no route could help right now.
inline std::vector<BlockPos> stands(const World& world, const BlockPos& from, const BlockPos& target,
                                    bool breaking, std::size_t limit = 4) {
    std::vector<BlockPos> open;
    for (int dy = -5; dy <= 3; ++dy) for (int dx = -3; dx <= 3; ++dx) for (int dz = -3; dz <= 3; ++dz) {
        const BlockPos p{target.x + dx, target.y + dy, target.z + dz};
        const BlockPos head{p.x, p.y + 1, p.z}, floor{p.x, p.y - 1, p.z};
        if (p == from || p == target || head == target || floor == target) continue;
        if (!world.canWalkOn(floor) || !world.canWalkThrough(p) || !world.canWalkThrough(head)) continue;
        if (terrain14::hazard(world, p) || terrain14::hazard(world, head)) continue;
        open.push_back(p);
    }
    std::stable_sort(open.begin(), open.end(), [&](const BlockPos& a, const BlockPos& b) {
        const auto away = [&](const BlockPos& p) {
            const long long x = p.x - from.x, y = p.y - from.y, z = p.z - from.z;
            return x * x + y * y + z * z;
        };
        return away(a) < away(b);
    });
    std::vector<BlockPos> result;
    for (const auto& p : open) {
        const sdk::Vec3 eye{p.x + .5f, p.y + 1.62f, p.z + .5f};
        if (breaking ? !visibleBlock(world, eye, target) : !visibleFace(world, eye, target).has_value()) continue;
        result.push_back(p);
        if (result.size() == limit) break;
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
    void placed() { progress = true; }
    std::size_t pending() const { return later.size(); }
    const std::map<std::string, int>& lacking() const { return missing; }
    Next finished() const {
        if (later.empty()) return Next::Done;
        if (progress) return Next::Again;
        return missing.empty() ? Next::Done : Next::WaitForMaterial;
    }
    std::vector<Cell> take() {
        auto cells = std::move(later);
        clear();
        return cells;
    }
private:
    std::vector<Cell> later;
    std::map<std::string, int> missing;
    bool progress = false;
};
}
