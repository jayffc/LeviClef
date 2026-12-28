#pragma once
#include "Combat.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

// Where to throw things so that they do not come back.
namespace levibatone::bot::disposal {
// What becomes of a thing thrown from here.
enum class Sink { Near /* lies about at the player's feet */, Ground, Water, Deep, Lava };
struct Landing { Sink sink = Sink::Near; BlockPos at{}; float flat = 0; };
struct Throw { float yaw = 0, pitch = 0; Sink sink = Sink::Near; BlockPos at{}; };

inline constexpr float kReach = 2.2f; // Closer than that it is picked up again.
inline constexpr float kHand = 1.3f;  // above the feet

inline bool lava(std::string_view name) { return name == "lava" || name == "flowing_lava"; }
inline bool water(std::string_view name) { return name == "water" || name == "flowing_water"; }

// The way of a thrown thing: a push of 0.3 blocks a tick along the look and a little upward.
inline Landing flight(const World& world, const sdk::Vec3& feet, float yaw, float pitch, float push = .3f) {
    constexpr float kTurn = 3.14159265f / 180.f;
    float x = feet.x, y = feet.y + kHand, z = feet.z;
    float dx = -std::sin(yaw * kTurn) * std::cos(pitch * kTurn) * push, dy = .1f - std::sin(pitch * kTurn) * push,
          dz = std::cos(yaw * kTurn) * std::cos(pitch * kTurn) * push;
    const auto cell = [](float px, float py, float pz) { return BlockPos{int(std::floor(px)), int(std::floor(py)), int(std::floor(pz))}; };
    const auto open = [&](const BlockPos& p) { return world.canWalkThrough(p); };
    const auto end = [&](const BlockPos& p) {
        const float flat = std::hypot(x - feet.x, z - feet.z);
        const auto name = terrain14::name(world, p);
        if (lava(name)) return Landing{Sink::Lava, p, flat};
        if (flat < kReach && y > feet.y - 1.6f) return Landing{Sink::Near, p, flat};
        if (water(name)) return Landing{Sink::Water, p, flat};
        return Landing{y < feet.y - 2.6f ? Sink::Deep : flat < kReach ? Sink::Near : Sink::Ground, p, flat};
    };
    for (int tick = 0; tick < 90; ++tick) {
        dy -= .04f;
        const auto liquid = [&](const BlockPos& p) { const auto n = terrain14::name(world, p); return lava(n) || water(n); };
        if (const auto p = cell(x + dx, y, z); liquid(p)) { x += dx; return end(p); } else if (open(p)) x += dx; else dx = 0;
        if (const auto p = cell(x, y, z + dz); liquid(p)) { z += dz; return end(p); } else if (open(p)) z += dz; else dz = 0;
        if (const auto p = cell(x, y + dy, z); liquid(p)) { y += dy; return end(p); }
        else if (open(p)) y += dy;
        else if (dy < 0) return end(cell(x, y, z));
        else dy = 0;
        dx *= .98f; dy *= .98f; dz *= .98f;
    }
    return end(cell(x, y, z));
}

inline constexpr std::array<float, 7> kPitches{-20.f, -5.f, 10.f, 25.f, 40.f, 55.f, 70.f};
// The best throw from here into lava, water or a deep place; one that also hits when it is a little off.
inline std::optional<Throw> best(const World& world, const sdk::Vec3& feet) {
    constexpr int kTurns = 24;
    std::array<std::array<Landing, kPitches.size()>, kTurns> all;
    bool any = false;
    for (int turn = 0; turn < kTurns; ++turn) for (std::size_t i = 0; i < kPitches.size(); ++i) {
        all[turn][i] = flight(world, feet, turn * 360.f / kTurns, kPitches[i]);
        any |= all[turn][i].sink >= Sink::Water;
    }
    if (!any) return {};
    std::optional<Throw> found; int most = 0;
    for (int turn = 0; turn < kTurns; ++turn) for (int i = 0; i < int(kPitches.size()); ++i) {
        const auto& hit = all[turn][i];
        if (hit.sink < Sink::Water) continue;
        int good = 0;
        for (int a = -1; a <= 1; ++a) for (int b = -1; b <= 1; ++b) {
            const int j = i + b;
            if (j >= 0 && j < int(kPitches.size())) good += all[(turn + a + kTurns) % kTurns][j].sink >= Sink::Water;
        }
        if (good < 4) continue; // Pure luck.
        const int score = good + (hit.sink == Sink::Lava ? 20 : hit.sink == Sink::Water ? 10 : 0);
        if (score > most) { most = score; found = Throw{turn * 360.f / kTurns, kPitches[i], hit.sink, hit.at}; }
    }
    return found;
}

inline bool besideLava(const World& world, const BlockPos& p) {
    for (int dx = -1; dx <= 1; ++dx) for (int dz = -1; dz <= 1; ++dz) for (int down = 0; down <= 3; ++down) {
        const BlockPos cell{p.x + dx, p.y - down, p.z + dz};
        if (lava(terrain14::name(world, cell))) return true;
        if (!world.canWalkThrough(cell)) break;
    }
    return false;
}

// Lava and water around with nothing on top.
inline std::vector<BlockPos> pools(const World& world, const BlockPos& here) {
    std::vector<BlockPos> found;
    for (int dx = -15; dx <= 15; ++dx) for (int dz = -15; dz <= 15; ++dz) for (int dy = 1; dy >= -6; --dy) {
        const BlockPos p{here.x + dx, here.y + dy, here.z + dz};
        const auto name = terrain14::name(world, p);
        if (!lava(name) && !water(name)) continue;
        if (world.canWalkThrough({p.x, p.y + 1, p.z})) found.push_back(p);
        break;
    }
    return found;
}

struct Place { BlockPos stand; Throw aim; };
// A place to throw from, two or three blocks from the liquid, a short walk away.
inline std::optional<Place> pool(const World& world, const BlockPos& here) {
    const auto liquid = pools(world, here);
    if (liquid.empty()) return {};
    int looks = 0; std::optional<Throw> aim;
    const auto good = [&](const BlockPos& cell) {
        if (looks >= 16 || besideLava(world, cell)) return false;
        if (std::none_of(liquid.begin(), liquid.end(), [&](const BlockPos& p) {
                const int far = std::max(std::abs(p.x - cell.x), std::abs(p.z - cell.z));
                return far >= 2 && far <= 3 && p.y < cell.y && p.y >= cell.y - 4;
            })) return false;
        ++looks;
        const auto to = best(world, {cell.x + .5f, float(cell.y), cell.z + .5f});
        if (!to || to->sink == Sink::Deep) return false;
        aim = to; return true;
    };
    if (good(here)) return Place{here, *aim};
    if (const auto way = combat::nearest(world, here, 500, good, [&](const BlockPos& cell) { return besideLava(world, cell); })) return Place{way->end, *aim};
    return {};
}

inline constexpr std::array<std::array<int, 2>, 4> kSides{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
// Things are picked up through a wall as well. Whether what lies in this cell comes back to somebody
// whose feet are in that one.
inline bool reaches(const BlockPos& feet, const BlockPos& lies) {
    return std::abs(feet.x - lies.x) <= 1 && std::abs(feet.z - lies.z) <= 1 && lies.y >= feet.y && lies.y <= feet.y + 2;
}
// How many cells above the top of the hole have to be free for the throw.
inline int above(const BlockPos& feet, const BlockPos& top) { return feet.y + 1 - top.y; }
// What has to be dug for a hole two blocks deep right beside the feet, from the top; nothing when
// it cannot be there. In a narrow tunnel it is a niche in the wall, on the way down some stairs the
// step behind the feet: there it begins at their height.
inline std::vector<BlockPos> pitCells(const World& world, const BlockPos& feet, const BlockPos& top, bool niche) {
    if (above(feet, top) < 1 || above(feet, top) > 2 || world.classify(feet) != World::Class::Air) return {};
    std::vector<BlockPos> dig;
    for (int up = above(feet, top); up >= 1; --up) {
        const BlockPos p{top.x, top.y + up, top.z};
        // No grass or flowers either: the look at the ground would end there.
        if (world.classify(p) == World::Class::Air || (p.y > feet.y && world.canWalkThrough(p))) continue;
        if (!niche || !terrain14::diggable(world, p) || terrain14::looseAbove(world, p) != 0) return {};
        dig.push_back(p);
    }
    for (int d = 0; d < 2; ++d) {
        const BlockPos p{top.x, top.y - d, top.z};
        if (!terrain14::diggable(world, p)) return {};
        for (const auto& [dx, dz] : kSides) if (const BlockPos side{p.x + dx, p.y, p.z + dz}; side != feet && !world.canWalkOn(side)) return {};
        dig.push_back(p);
    }
    if (!world.canWalkOn({top.x, top.y - 2, top.z})) return {};
    return dig;
}
// `ahead`: the cells the bot goes through next. The hole is where nothing comes back from there.
inline std::optional<Place> pit(const World& world, const BlockPos& here, const std::vector<BlockPos>& ahead, auto&& quick) {
    std::optional<BlockPos> top;
    const auto good = [&](const BlockPos& cell) {
        if (!combat::standable(world, cell) || besideLava(world, cell)) return false;
        for (const bool niche : {false, true}) for (const int up : {-1, 0}) for (const auto& [dx, dz] : kSides) {
            const BlockPos p{cell.x + dx, cell.y + up, cell.z + dz}, bottom{p.x, p.y - 1, p.z};
            // From another place it comes past here first.
            if (cell != here && dx * (here.x - cell.x) + dz * (here.z - cell.z) > (here.y < cell.y ? -1 : 0)) continue;
            if (std::any_of(ahead.begin(), ahead.end(), [&](const BlockPos& next) {
                    return reaches(next, bottom) || (next.x == p.x && next.z == p.z && std::abs(next.y - p.y) <= 1); })) continue;
            const auto dig = pitCells(world, cell, p, niche);
            if (!dig.empty() && std::all_of(dig.begin(), dig.end(), quick)) { top = p; return true; }
        }
        return false;
    };
    BlockPos stand = here;
    if (!good(here)) {
        const auto way = combat::nearest(world, here, 150, good);
        if (!way) return {};
        stand = way->end;
    }
    // The look at which it drops into the middle of the hole.
    const float yaw = std::atan2(-float(top->x - stand.x), float(top->z - stand.z)) * 180.f / 3.14159265f;
    return Place{stand, {yaw, 52.f, Sink::Deep, *top}};
}
}
