#pragma once
#include "AimController.hpp"
#include "Combat.hpp"
#include "PlayerPosition.hpp"
#include "Terrain14.hpp"
#include "World.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

// The fight in the End, as far as it can be worked out without the game: where an
// arrow goes, where to stand, and what is left of the crystals.
namespace levibatone::bot::dragon {

// Actor types, numbered as in HuntTargets.hpp.
constexpr int kDragon = 2869, kCrystal = 71, kCloud = 95, kBall = 4194383;
constexpr float kBreath = 6.8f;  // its breath reaches six blocks around where it came down
constexpr int kDraw = 24;        // the bow is at full strength after 20 ticks
constexpr int kReload = 45;      // until it shows whether an arrow has hit
constexpr float kPi = 3.14159265f;

inline double between(const BlockPos& a, const BlockPos& b) { const double x = a.x - b.x, y = a.y - b.y, z = a.z - b.z; return x * x + y * y + z * z; }
inline float apart(const sdk::Vec3& a, float x, float z) { return std::hypot(a.x - x, a.z - z); }

// An arrow shot at full strength: 3 blocks per tick, of which it loses a hundredth,
// and it falls faster by a twentieth of a block every tick. Calls `each` with the way
// so far and the height above the bow.
template <class Each>
void fly(double up, Each each) {
    double x = 0, y = 0, vx = 3 * std::cos(up), vy = 3 * std::sin(up);
    for (int tick = 1; tick <= 90; ++tick) {
        if (!each(x, y, x + vx, y + vy, tick)) return;
        x += vx; y += vy; vx *= .99; vy = vy * .99 - .05;
    }
}
struct Flight { double height = -1e9; int ticks = 0; };
inline Flight at(double up, double range) {
    Flight f;
    fly(up, [&](double x0, double y0, double x1, double y1, int tick) {
        if (x1 < range) return true;
        f = {y0 + (y1 - y0) * (range - x0) / std::max(1e-6, x1 - x0), tick};
        return false;
    });
    return f;
}
struct Shot { sdk::Vec2 look; int ticks = 0; };
inline sdk::Vec3 bow(sdk::Vec3 eye) { eye.y -= .1f; return eye; }
// Where to look to hit that point by the flatter of the two ways.
inline std::optional<Shot> aim(const sdk::Vec3& eye, const sdk::Vec3& target) {
    const auto from = bow(eye);
    const double range = std::hypot(target.x - from.x, target.z - from.z), high = target.y - from.y;
    if (range < 1) return {};
    double low = std::atan2(high, range), top = low;
    for (;; top += .02) {
        if (top > 1.35) return {};
        if (at(top, range).height >= high) break;
        low = top;
    }
    for (int i = 0; i < 14; ++i) { const double mid = (low + top) / 2; (at(mid, range).height < high ? low : top) = mid; }
    return Shot{{float(-top * 180 / kPi), AimController::angles(from, target).y}, at(top, range).ticks};
}
// Nothing in the way, down to `spare` blocks before the target.
inline bool clear(const World& world, const sdk::Vec3& eye, const sdk::Vec3& target, const Shot& shot, double spare) {
    const auto from = bow(eye);
    const double range = std::hypot(target.x - from.x, target.z - from.z) - spare, dx = (target.x - from.x) / (range + spare), dz = (target.z - from.z) / (range + spare);
    bool open = true;
    fly(-shot.look.x * kPi / 180, [&](double x0, double y0, double x1, double y1, int) {
        const int parts = std::max(1, int(std::ceil(std::hypot(x1 - x0, y1 - y0) / .35)));
        for (int i = 0; i < parts && open; ++i) {
            const double x = x0 + (x1 - x0) * i / parts, y = y0 + (y1 - y0) * i / parts;
            if (x >= range) return false;
            for (const double off : {-.2, .2}) {
                const BlockPos p{int(std::floor(from.x + dx * x)), int(std::floor(from.y + y + off)), int(std::floor(from.z + dz * x))};
                open = open && (world.canWalkThrough(p) || terrain14::burning(world, p));
            }
        }
        return open && x1 < range;
    });
    return open;
}

// The crystal floats in the middle of a pillar; the two smallest but one have a cage.
inline sdk::Vec3 heart(const sdk::Vec3& crystal) { return {crystal.x, crystal.y + 1.f, crystal.z}; }
inline bool caged(const World& world, const sdk::Vec3& crystal) {
    const BlockPos c{int(std::floor(crystal.x)), int(std::floor(crystal.y + .1f)), int(std::floor(crystal.z))};
    for (const auto& [x, z] : {std::pair{2, 0}, {-2, 0}, {0, 2}, {0, -2}}) if (terrain14::name(world, {c.x + x, c.y + 1, c.z + z}) == "iron_bars") return true;
    return false;
}
// The ground at that column, near a height.
inline std::optional<BlockPos> ground(const World& world, int x, int z, int about) {
    for (int d = 0; d <= 14; ++d) for (const int y : {about + d, about - d}) if (combat::standable(world, {x, y, z})) return BlockPos{x, y, z};
    return {};
}
// Columns around a pillar to shoot from, the nearest to the player first.
inline std::vector<BlockPos> around(const sdk::Vec3& crystal, const BlockPos& me) {
    std::vector<BlockPos> out;
    for (const int far : {24, 30, 36, 42, 48}) for (int i = 0; i < 20; ++i) {
        const float a = i * kPi / 10;
        const BlockPos p{int(std::floor(crystal.x + far * std::cos(a))), me.y, int(std::floor(crystal.z + far * std::sin(a)))};
        const double middle = std::hypot(p.x, p.z);
        if (middle < 70 && middle > 7) out.push_back(p);
    }
    std::sort(out.begin(), out.end(), [&](const auto& a, const auto& b) { return between(a, me) < between(b, me); });
    return out;
}
inline bool breathed(const std::vector<sdk::Vec3>& clouds, const sdk::Vec3& at, float reach = kBreath) {
    return std::any_of(clouds.begin(), clouds.end(), [&](const auto& c) { return std::abs(c.y - at.y) < 4 && apart(at, c.x, c.z) < reach; });
}
// Where a ball of its breath comes down, seen twice; the first time it is taken to come for the player.
inline sdk::Vec3 impact(const sdk::Vec3& at, const std::optional<sdk::Vec3>& before, const sdk::Vec3& me) {
    if (!before) return me;
    const sdk::Vec3 v{at.x - before->x, at.y - before->y, at.z - before->z};
    if (v.y > -.05f) return me;
    const float t = std::max(0.f, (me.y - at.y) / v.y);
    return {at.x + v.x * t, me.y, at.z + v.z * t};
}
// The nearest part of its body, whose edges the sword may miss.
inline sdk::Vec3 belly(const sdk::Vec3& eye, const sdk::Vec3& body) {
    return {std::clamp(eye.x, body.x - 1.7f, body.x + 1.7f), std::clamp(eye.y, body.y + .3f, body.y + 3.f), std::clamp(eye.z, body.z - 1.7f, body.z + 1.7f)};
}
inline bool reaches(const sdk::Vec3& eye, const sdk::Vec3& body) {
    const auto p = belly(eye, body);
    return std::hypot(p.x - eye.x, p.y - eye.y, p.z - eye.z) < 2.75f;
}
// What a shot that went wrong is corrected by, in degrees: a little more, a little less, and so on.
inline float correction(int misses) {
    static constexpr std::array<float, 9> off{0, 0, .8f, -.8f, 1.6f, -1.6f, 2.6f, -2.6f, 3.8f};
    return off[std::size_t(misses) % off.size()];
}

}
