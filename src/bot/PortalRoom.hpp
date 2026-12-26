#pragma once
// The room of the End portal: where to look for it, and where to stand in it.
#include "Combat.hpp"
#include "EndPortal.hpp"
#include "Pathfinder.hpp"
#include "StrongholdSurvey.hpp"
#include <algorithm>
#include <chrono>
#include <optional>
#include <vector>
namespace levibatone::bot::endportal {
// Looks through the rock around a place, nearest first and spread over ticks.
// A side of the ring is three frames long, so every third block is enough.
class RingScan {
public:
    explicit RingScan(const BlockPos& from, int chunks = 5) : start(from), limit(chunks) {}
    const BlockPos& origin() const { return start; }
    bool done() const { return ring_ > limit; }
    const std::optional<BlockPos>& hint() const { return frame; } // a frame without the rest: some of it was not loaded
    std::optional<BlockPos> run(const World& world, int cells, int milliseconds) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
        for (int n = 0; ring_ <= limit;) {
            const int x = index % 16, z = index / 16 % 16, y = kLow + index / 256;
            if (++index >= 256 * (kHigh - kLow)) { nextChunk(); continue; }
            if ((x + z) % 3) continue;
            const BlockPos p{((start.x >> 4) + cx) * 16 + x, y, ((start.z >> 4) + cz) * 16 + z};
            if (terrain14::name(world, p) == "end_portal_frame") {
                for (int dx = -2; dx <= 2; ++dx) for (int dz = -2; dz <= 2; ++dz)
                    if (const BlockPos c{p.x + dx, p.y, p.z + dz}; ring(world, c)) return c;
                frame = p;
            }
            if (++n >= cells || (n % 256 == 0 && std::chrono::steady_clock::now() >= deadline)) break;
        }
        return {};
    }
private:
    static constexpr int kLow = -62, kHigh = 100;
    void nextChunk() {
        index = 0;
        do {
            if (++cz > ring_) { cz = -ring_; if (++cx > ring_) { ++ring_; cx = cz = -ring_; } }
        } while (ring_ <= limit && std::max(std::abs(cx), std::abs(cz)) != ring_);
    }
    BlockPos start;
    int limit, ring_ = 0, cx = 0, cz = 0, index = 0;
    std::optional<BlockPos> frame;
};
inline int apart(const BlockPos& a, const BlockPos& b) { return std::max(std::abs(a.x - b.x), std::abs(a.z - b.z)); }
// Two blocks or less from lava at foot height: one push, and the player is in it.
inline bool poolBeside(const World& world, const BlockPos& p) {
    for (int dx = -2; dx <= 2; ++dx) for (int dz = -2; dz <= 2; ++dz) for (int dy = -1; dy <= 0; ++dy)
        if (const auto n = terrain14::name(world, {p.x + dx, p.y + dy, p.z + dz}); n == "lava" || n == "flowing_lava") return true;
    return false;
}
// Floor and stairs around the ring; never on the frames, with lava below them.
inline std::vector<BlockPos> floor(const World& world, const BlockPos& c) {
    std::vector<BlockPos> cells;
    for (int dy = 1; dy >= -2; --dy) for (int dx = -4; dx <= 4; ++dx) for (int dz = -4; dz <= 4; ++dz)
        if (const BlockPos p{c.x + dx, c.y + dy, c.z + dz}; apart(p, c) >= 3 && combat::standable(world, p) && !poolBeside(world, p)) cells.push_back(p);
    return cells;
}
// Where no route should lead: over the ring with the lava below it, and along the open pools.
inline std::vector<Pathfinder::Shun> avoid(const World& world, const BlockPos& c) {
    std::vector<Pathfinder::Shun> places{{c, 3, 400}};
    for (int dy = -3; dy <= -1; ++dy) for (int dx = -9; dx <= 9; ++dx) for (int dz = -12; dz <= 12; ++dz)
        if (const BlockPos p{c.x + dx, c.y + dy, c.z + dz}; apart(p, c) > 1 && places.size() < 24)
            if (const auto n = terrain14::name(world, p); n == "lava" || n == "flowing_lava") places.push_back({p, 2, 60});
    return places;
}
inline std::optional<BlockPos> spawner(const World& world, const BlockPos& c) {
    for (int dy = -3; dy <= 3; ++dy) for (int dx = -9; dx <= 9; ++dx) for (int dz = -9; dz <= 9; ++dz)
        if (const BlockPos p{c.x + dx, c.y + dy, c.z + dz}; terrain14::name(world, p) == "mob_spawner") return p;
    return {};
}
// From here, at an angle to where the eye flew: nearer to the goal, and far enough aside for a second bearing.
inline BlockPos aside(const BlockPos& here, const EyeRay& ray, int side, double reach = 96) {
    const double turn = side * .87, x = ray.dx * std::cos(turn) - ray.dz * std::sin(turn), z = ray.dx * std::sin(turn) + ray.dz * std::cos(turn);
    return {here.x + int(std::lround(x * reach)), here.y, here.z + int(std::lround(z * reach))};
}
}
