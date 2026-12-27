#pragma once
// Obsidian from lava and water. A spring sits in one hole of the floor, and lava
// is brought with the bucket to the hole beside it: it hardens there at once, on
// rock and away from the lava, so nothing that drops can burn.
#include "Combat.hpp"
#include "Ray18.hpp"
#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
namespace levibatone::bot::foundry {
inline constexpr int kLavaPool = 12, kWaterPool = 3; // cells of surface worth walking to
inline bool liquid(std::string_view n) { return n == "water" || n == "flowing_water" || n == "lava" || n == "flowing_lava"; }
// Still liquid that a bucket can be dipped into from above.
inline bool surface(const World& w, const BlockPos& p, std::string_view kind) {
    return terrain14::name(w, p) == kind && w.classify(BlockPos{p.x, p.y + 1, p.z}) == World::Class::Air;
}
// What has run somewhere is called like its spring once it is at rest, but a bucket takes only
// the spring. Every state of a block is one object in the game, so cells in the same state are the
// same object. What runs gets lower from cell to cell: four alike in a square, or two on top of
// each other, are springs. The rest is learned from what the bucket takes.
class Springs {
public:
    // For cells of the surface only: further down everything falls alike.
    bool sure(const World& w, const BlockPos& p) {
        const void* own = w.getBlock(p);
        if (!own) return false;
        if (among(springs, own)) return true;
        const auto same = [&](int x, int y, int z) { return w.getBlock(BlockPos{p.x + x, p.y + y, p.z + z}) == own; };
        bool found = same(0, -1, 0);
        for (const int x : {-1, 1}) for (const int z : {-1, 1}) found |= same(x, 0, 0) && same(0, 0, z) && same(x, 0, z);
        if (found) add(own, terrain14::name(w, p));
        return found;
    }
    // Of no use: refused twice before, or it is known what a spring of this kind looks like.
    bool flow(const World& w, const BlockPos& p) {
        if (sure(w, p)) return false;
        const void* own = w.getBlock(p); const auto name = terrain14::name(w, p);
        return std::count(flows.begin(), flows.end(), own) > 1 || std::any_of(springs.begin(), springs.end(), [&](const auto& s) { return s.second == name; });
    }
    void took(const void* block, std::string_view name) { if (block && !among(springs, block)) add(block, name); }
    void refused(const void* block) { if (block && !among(springs, block)) flows.push_back(block); }
    void clear() { springs.clear(); flows.clear(); }
private:
    static bool among(const std::vector<std::pair<const void*, std::string>>& list, const void* block) {
        return std::any_of(list.begin(), list.end(), [&](const auto& s) { return s.first == block; });
    }
    void add(const void* block, std::string_view name) { std::erase(flows, block); springs.emplace_back(block, std::string(name)); }
    std::vector<std::pair<const void*, std::string>> springs;
    std::vector<const void*> flows;
};
inline std::vector<BlockPos> surfaces(const World& w, const BlockPos& at, std::string_view kind, int radius, int height) {
    std::vector<BlockPos> cells;
    for (int dy = height; dy >= -height; --dy) for (int dx = -radius; dx <= radius; ++dx) for (int dz = -radius; dz <= radius; ++dz)
        if (const BlockPos p{at.x + dx, at.y + dy, at.z + dz}; surface(w, p, kind)) cells.push_back(p);
    return cells;
}
// What the crosshair meets with a bucket: an empty one stops at any liquid, a full one passes through.
inline v18::Hit look(const World& w, const sdk::Vec3& eye, const sdk::Vec2& rotation, bool empty) {
    return v18::ray(eye, rotation, [&](const BlockPos& p) {
        if (liquid(terrain14::name(w, p))) return !empty;
        return w.canWalkThrough(p);
    }, 4.f);
}
inline sdk::Vec3 top(const BlockPos& p) { return {p.x + .5f, p.y + .8f, p.z + .5f}; }
// Where to aim to pour into a hole: at its floor, or nothing when that is out of sight.
inline std::optional<sdk::Vec2> pour(const World& w, const sdk::Vec3& eye, const BlockPos& p) {
    std::optional<sdk::Vec2> best; float least = 1e9f;
    for (const float x : {-.35f, 0.f, .35f}) for (const float z : {-.35f, 0.f, .35f}) {
        const auto a = AimController::angles(eye, {p.x + .5f + x, p.y - .02f, p.z + .5f + z});
        const auto hit = look(w, eye, a, false); const float score = std::abs(x) + std::abs(z);
        if (score < least && hit.valid && hit.face == 1 && hit.pos == BlockPos{p.x, p.y - 1, p.z}) { least = score; best = a; }
    }
    return best;
}
// The best cell to dip into from here: close, and most likely a source and not a rivulet.
inline std::optional<BlockPos> dip(const World& w, const sdk::Vec3& eye, const std::vector<BlockPos>& cells) {
    std::optional<BlockPos> best; float least = 1e9f;
    for (const auto& c : cells) {
        const auto t = top(c); const float far = std::hypot(t.x - eye.x, t.y - eye.y, t.z - eye.z);
        if (far > 3.9f) continue;
        const auto n = terrain14::name(w, c); float score = far;
        for (const BlockPos d : {BlockPos{1,0,0}, {-1,0,0}, {0,0,1}, {0,0,-1}}) {
            const BlockPos q{c.x + d.x, c.y, c.z + d.z}; const auto beside = terrain14::name(w, q);
            if (beside != n && !w.isSolid(q)) score += 3.f;
        }
        if (score >= least) continue;
        if (const auto hit = look(w, eye, AimController::angles(eye, t), true); hit.valid && hit.pos == c) { least = score; best = c; }
    }
    return best;
}
// Where to stand for that. Not right beside lava while there is another place.
inline std::vector<BlockPos> stands(const World& w, const BlockPos& here, std::vector<BlockPos> cells, const std::vector<BlockPos>& bad) {
    std::sort(cells.begin(), cells.end(), [&](const auto& a, const auto& b) {
        const auto d = [&](const BlockPos& p) { return std::hypot(p.x - here.x, p.y - here.y, p.z - here.z); };
        return d(a) < d(b);
    });
    if (cells.size() > 120) cells.resize(120);
    const auto among = [](const std::vector<BlockPos>& list, const BlockPos& p) { return std::find(list.begin(), list.end(), p) != list.end(); };
    std::vector<BlockPos> seen, clear, beside;
    for (const auto& c : cells) for (int dy = 1; dy <= 3; ++dy) for (int dx = -3; dx <= 3; ++dx) for (int dz = -3; dz <= 3; ++dz) {
        const BlockPos s{c.x + dx, c.y + dy, c.z + dz};
        if (!combat::standable(w, s) || among(seen, s)) continue;
        seen.push_back(s);
        if (among(bad, s) || !dip(w, combat::eyeIn(s), cells)) continue;
        bool hot = false;
        for (int x = -1; x <= 1; ++x) for (int z = -1; z <= 1; ++z) for (int y = -1; y <= 0; ++y)
            hot |= terrain14::hazard(w, {s.x + x, s.y + y, s.z + z});
        (hot ? beside : clear).push_back(s);
        if (clear.size() >= 24) return clear;
    }
    if (clear.empty()) clear = std::move(beside);
    // No shore at all: a niche in the rock at the rim, one block above the surface.
    if (clear.empty()) for (const auto& c : cells) for (const BlockPos d : {BlockPos{1,0,0}, {-1,0,0}, {0,0,1}, {0,0,-1}}) {
        const BlockPos s{c.x + d.x, c.y + 1, c.z + d.z}, head{s.x, s.y + 1, s.z};
        const auto free = [&](const BlockPos& p) { return (w.canWalkThrough(p) || terrain14::diggable(w, p)) && !terrain14::hazard(w, p) && !terrain14::fluidAdjacent(w, p); };
        if (!among(clear, s) && !among(bad, s) && w.canWalkThrough({c.x, c.y + 2, c.z}) && w.isSolid({s.x, s.y - 1, s.z}) && free(s) && free(head)) clear.push_back(s);
    }
    return clear;
}
struct Site { BlockPos stand, mould, spring; bool wet = false; }; // both holes are level with the floor; wet: the spring was poured
inline bool firm(const World& w, const BlockPos& p) { return w.isSolid(p) && terrain14::fullSupport26(w, p) && !terrain14::falling(terrain14::name(w, p)); }
// What is still to be dug, in this order.
inline std::vector<BlockPos> toDig(const World& w, const Site& s) {
    std::vector<BlockPos> cells;
    for (const BlockPos p : {BlockPos{s.mould.x, s.mould.y + 1, s.mould.z}, s.mould, s.spring})
        if (!w.canWalkThrough(p) && !liquid(terrain14::name(w, p))) cells.push_back(p);
    return cells;
}
// Rock on all sides and below, so that neither of the two can run out.
inline bool tight(const World& w, const Site& s) {
    const int dx = s.mould.x - s.stand.x, dz = s.mould.z - s.stand.z;
    if (!firm(w, {s.stand.x, s.stand.y - 1, s.stand.z}) || !firm(w, {s.spring.x + dx, s.spring.y, s.spring.z + dz})) return false;
    for (const auto& p : {s.mould, s.spring})
        if (!firm(w, {p.x, p.y - 1, p.z}) || !firm(w, {p.x + dz, p.y, p.z + dx}) || !firm(w, {p.x - dz, p.y, p.z - dx})) return false;
    return true;
}
inline std::optional<Site> site(const World& w, const BlockPos& here, const std::vector<BlockPos>& bad) {
    std::optional<Site> best; double least = 1e9;
    for (int dx = -7; dx <= 7; ++dx) for (int dz = -7; dz <= 7; ++dz) for (int dy = -3; dy <= 3; ++dy) {
        const BlockPos s{here.x + dx, here.y + dy, here.z + dz};
        if (!combat::standable(w, s) || std::find(bad.begin(), bad.end(), s) != bad.end() || combat::lavaBeside(w, s)) continue;
        for (const BlockPos d : {BlockPos{1,0,0}, {-1,0,0}, {0,0,1}, {0,0,-1}}) {
            const Site option{s, {s.x + d.x, s.y - 1, s.z + d.z}, {s.x + 2 * d.x, s.y - 1, s.z + 2 * d.z}};
            const BlockPos above{option.mould.x, option.mould.y + 1, option.mould.z};
            if (!firm(w, option.mould) || !firm(w, option.spring) || !terrain14::diggable(w, option.mould) || !terrain14::diggable(w, option.spring) ||
                !tight(w, option) || terrain14::hazard(w, above) || (!w.canWalkThrough(above) && !terrain14::diggable(w, above))) continue;
            const double score = std::sqrt(double(dx * dx + dy * dy + dz * dz)) + 2. * toDig(w, option).size();
            if (score < least) { least = score; best = option; }
        }
    }
    return best;
}
}
