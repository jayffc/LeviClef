#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>
#include "AimController.hpp"
#include "Ray18.hpp"
#include "Terrain14.hpp"
#include "World.hpp"

namespace levibatone::bot::combat {

// Actor types and categories, numbered as in HuntTargets.hpp.
constexpr int kMonsters = 0xB00, kSkeletons = 0x110B00, kPiglin = 2939, kCreeper = 2849, kBlaze = 2859, kFireball = 4194398;
constexpr int kSilverfish = 264999;
constexpr int kUndead = 0x10B00; // zombies and skeletons: the sun burns them
constexpr int kWitherSkeleton = 1116976; // has a sword, not a bow
// These only fight back, and hitting one turns its whole group hostile.
constexpr std::array kPeaceful{2854 /* enderman */, 68388 /* zombified piglin */};

constexpr float kReach = 3.f;     // from the eyes to the body of a monster
constexpr float kPersonal = 2.4f; // closer than this it can hit as well
// A spear reaches farther than a sword but does nothing right in front, and needs a second between two thrusts.
constexpr float kSpearNear = 2.2f, kSpearFar = 4.2f;
constexpr int kThrust = 21;
inline bool isSpear(const std::string& item) { return item.ends_with("_spear"); }
constexpr int kSwing = 10;        // a monster just hit cannot be hurt for half a second
// A creeper blows up a second and a half after coming within 3 blocks, unless the
// player gets 7 blocks away or out of its sight.
constexpr int kFuse = 10;         // hit it that long, then run
constexpr float kLit = 3.f, kSafe = 7.5f;

struct Threat {
    sdk::Vec3 at;    // where it stands
    sdk::Vec3 aim;   // a visible point of its body
    float range = 0; // from the eyes to that point
    float flat = 0;  // horizontally between both bodies
    bool shoots = false, creeper = false;
    void* actor = nullptr; // identity only
    bool blaze = false, tiny = false;
};

// Whether to stop for it. A traveller outruns what is not in the way.
inline bool worthStopping(const Threat& t, const sdk::Vec3& me, bool travelling, const std::optional<sdk::Vec3>& ahead) {
    if (!travelling) return t.shoots || t.flat <= 6.f;
    if (t.flat <= 1.6f || (t.creeper && t.flat <= kLit + .5f)) return true;
    if (!ahead || t.flat > (t.shoots ? 4.f : 5.f)) return false;
    const float dx = ahead->x - me.x, dz = ahead->z - me.z, n = std::hypot(dx, dz);
    return n > .01f && ((t.aim.x - me.x) * dx + (t.aim.z - me.z) * dz) / n > .7f * t.flat;
}

inline bool standable(const World& world, const BlockPos& p) {
    return world.canWalkThrough(p) && world.canWalkThrough({p.x, p.y + 1, p.z}) && world.canWalkOn({p.x, p.y - 1, p.z}) &&
           !terrain14::hazard(world, p) && !terrain14::hazard(world, {p.x, p.y + 1, p.z}) && !terrain14::hazard(world, {p.x, p.y - 1, p.z});
}

// Where a hit may throw the player down more than a few blocks or into lava: beside a drop
// with nothing at foot height in between, or on top of a fence.
inline bool ledge(const World& world, const BlockPos& p) {
    const auto floor = terrain14::name(world, {p.x, p.y - 1, p.z});
    if (floor.ends_with("fence") || floor.ends_with("_wall")) return true;
    for (int dx = -1; dx <= 1; ++dx) for (int dz = -1; dz <= 1; ++dz) {
        if ((!dx && !dz) || !world.canWalkThrough({p.x + dx, p.y, p.z + dz})) continue;
        bool deep = true;
        for (int d = 1; d <= 4 && deep; ++d) {
            const BlockPos below{p.x + dx, p.y - d, p.z + dz};
            if (world.classify(below) == World::Class::Dangerous) return true; // lava
            deep = world.canWalkThrough(below);
        }
        if (deep) return true;
    }
    return false;
}

// One blow there, and the player swims in it.
inline bool lavaBeside(const World& world, const BlockPos& p) {
    for (int dx = -3; dx <= 3; ++dx) for (int dz = -3; dz <= 3; ++dz) for (int down = 0; down <= 3; ++down) {
        const auto n = terrain14::name(world, {p.x + dx, p.y - down, p.z + dz});
        if (n == "lava" || n == "flowing_lava") return true;
    }
    return false;
}

// A lake of it anywhere around: no place to pick a fight that can wait.
inline bool lavaAround(const World& world, const BlockPos& p) {
    for (int dx = -10; dx <= 10; dx += 2) for (int dz = -10; dz <= 10; dz += 2) for (int down = -1; down <= 32; ++down) {
        const BlockPos cell{p.x + dx, p.y - down, p.z + dz};
        const auto n = terrain14::name(world, cell);
        if (n == "lava" || n == "flowing_lava") return true; // Nothing on the way down to it.
        if (!world.canWalkThrough(cell)) break;
    }
    return false;
}

// Whether a hard blow that throws the player that way ends in lava or in a long
// fall: nothing in the way for four blocks, and either of them below.
inline bool thrownDown(const World& world, const BlockPos& p, float dx, float dz) {
    const float length = std::hypot(dx, dz);
    if (length < .01f) return false;
    for (int d = 1; d <= 4; ++d) {
        BlockPos at{int(std::floor(p.x + .5f + dx / length * d)), p.y + 1, int(std::floor(p.z + .5f + dz / length * d))};
        // In the air it clears one block, but not one with another low above it.
        if (!world.canWalkThrough(at) || (!world.canWalkThrough({at.x, at.y - 1, at.z}) && !world.canWalkThrough({at.x, at.y + 1, at.z}))) return false;
        int fall = 0;
        for (--at.y; fall <= 12 && world.canWalkThrough(at); --at.y) ++fall;
        if (fall > 6 || world.classify(at) == World::Class::Dangerous) return true;
    }
    return false;
}
inline bool thrownDown(const World& world, const BlockPos& p, const sdk::Vec3& threat) {
    return thrownDown(world, p, p.x + .5f - threat.x, p.z + .5f - threat.z);
}
// Whichever way the blow comes from.
inline bool exposed(const World& world, const BlockPos& p) {
    for (int dx = -1; dx <= 1; ++dx) for (int dz = -1; dz <= 1; ++dz) if (thrownDown(world, p, float(dx), float(dz))) return true;
    return false;
}

inline v18::Hit between(const World& world, const sdk::Vec3& from, const sdk::Vec3& to) {
    const float length = std::hypot(to.x - from.x, to.y - from.y, to.z - from.z);
    return v18::ray(from, AimController::angles(from, to), [&](const BlockPos& p) { return world.canWalkThrough(p) || terrain14::burning(world, p); }, length);
}
// A line along the edge of a block is neither clear nor blocked for certain.
inline bool clearLine(const World& world, const sdk::Vec3& from, const sdk::Vec3& to) {
    const auto hit = between(world, from, to);
    return !hit.valid && !hit.uncertain;
}
inline bool blockedLine(const World& world, const sdk::Vec3& from, const sdk::Vec3& to) { return between(world, from, to).valid; }

struct Step { BlockPos cell; bool jump = false; };

// The way out of fire that touches the body: to the nearest cell without any,
// through more of it if there is no other way.
inline std::optional<Step> leaveFire(const World& world, const sdk::Vec3& feet) {
    const auto burns = [&](const BlockPos& p) { return terrain14::burning(world, p); };
    const auto passable = [&](const BlockPos& p) { return world.canWalkThrough(p) || burns(p); };
    const auto cell = [](float v) { return int(std::floor(v)); };
    const BlockPos here{cell(feet.x), cell(feet.y + .1f), cell(feet.z)};
    bool alight = false;
    for (const float dx : {-.31f, .31f}) for (const float dz : {-.31f, .31f}) for (int h = 0; h < 2; ++h)
        alight = alight || burns({cell(feet.x + dx), here.y + h, cell(feet.z + dz)});
    if (!alight) return {};
    std::vector<std::pair<BlockPos, Step>> queue{{here, {here, false}}};
    for (std::size_t next = 0; next < queue.size() && queue.size() < 160; ++next) {
        const auto [at, first] = queue[next];
        if (!burns(at) && !burns({at.x, at.y + 1, at.z}) && (next || world.canWalkOn({at.x, at.y - 1, at.z}))) return first; // Not over the edge the player stands on.
        for (int i = 0; i < 4; ++i) {
            const int x = at.x + (i == 0) - (i == 1), z = at.z + (i == 2) - (i == 3);
            for (const int y : {at.y, at.y + 1, at.y - 1, at.y - 2}) {
                const BlockPos to{x, y, z}, floor{x, y - 1, z};
                if (!passable(to) || !passable({x, y + 1, z}) || !world.canWalkOn(floor) || terrain14::hazard(world, floor)) continue;
                if ((y > at.y && !passable({at.x, at.y + 2, at.z})) || (y < at.y && !passable({x, at.y + 1, z}))) continue;
                if (std::none_of(queue.begin(), queue.end(), [&](const auto& q) { return q.first == to; }))
                    queue.push_back({to, next ? first : Step{to, y > at.y}});
                break;
            }
        }
    }
    return {};
}

// Every cell one step, one jump or a fall of up to `drop` blocks away.
template <class Visit>
void moves(const World& world, const BlockPos& here, int drop, Visit visit) {
    const auto passable = [&](int x, int y, int z) {
        return world.canWalkThrough({x, y, z}) && world.canWalkThrough({x, y + 1, z});
    };
    for (int dx = -1; dx <= 1; ++dx) for (int dz = -1; dz <= 1; ++dz) {
        if (!dx && !dz) continue;
        if (dx && dz && !(passable(here.x + dx, here.y, here.z) && passable(here.x, here.y, here.z + dz))) continue;
        BlockPos p{here.x + dx, here.y + 1, here.z + dz};
        if (standable(world, p)) {
            if (world.canWalkThrough({here.x, here.y + 2, here.z})) visit(Step{p, true});
            continue;
        }
        if (!passable(p.x, here.y, p.z)) continue;
        for (p.y = here.y; p.y >= here.y - drop && world.canWalkThrough(p); --p.y)
            if (standable(world, p)) { visit(Step{p, false}); break; }
    }
}
// The neighbouring cell that leads away from `threat`, or towards it.
inline std::optional<Step> step(const World& world, const BlockPos& here, const sdk::Vec3& threat, bool away, bool careful = false) {
    std::optional<Step> best;
    float bestScore = .3f; // a step that gains less is not worth it
    const auto distance = [&](const BlockPos& p) { return std::hypot(p.x + .5f - threat.x, p.z + .5f - threat.z); };
    moves(world, here, 1, [&](const Step& s) {
        const float gain = (distance(s.cell) - distance(here)) * (away ? 1.f : -1.f);
        if (gain > bestScore && !(away && s.jump) && !(careful && ledge(world, s.cell))) { bestScore = gain; best = s; }
    });
    return best;
}
struct Way { Step first; BlockPos end; int steps = 0; };
// The shortest walk to a cell that `accept` wants, if there is one nearby.
// It does not lead through what `avoid` names.
template <class Accept, class Avoid>
std::optional<Way> nearest(const World& world, BlockPos here, std::size_t limit, Accept accept, Avoid avoid) {
    // On the rim of a ledge the body is still up here, but over the cell below.
    int drop = 0;
    for (; drop < 3 && world.canWalkThrough({here.x, here.y - 1, here.z}); ++drop) --here.y;
    constexpr int kSide = 16, kUp = 7;
    std::vector<bool> seen((2 * kSide + 1) * (2 * kSide + 1) * (2 * kUp + 1));
    const auto fresh = [&](const BlockPos& p) {
        const int x = p.x - here.x + kSide, y = p.y - here.y + kUp, z = p.z - here.z + kSide;
        if (x < 0 || x > 2 * kSide || y < 0 || y > 2 * kUp || z < 0 || z > 2 * kSide) return false;
        const auto cell = (y * (2 * kSide + 1) + z) * (2 * kSide + 1) + x;
        if (seen[cell]) return false;
        seen[cell] = true;
        return true;
    };
    std::vector<Way> queue{{{}, here, 0}};
    fresh(here);
    for (std::size_t next = 0; next < queue.size() && next < limit; ++next) {
        const Way way = queue[next];
        if (next && accept(way.end)) {
            // Down first: a step to the side would lead back onto the ledge.
            if (drop > 1) return Way{Step{here}, way.end, way.steps + 1};
            return way;
        }
        moves(world, way.end, 3, [&](const Step& s) {
            if (fresh(s.cell) && !avoid(s.cell)) queue.push_back({next ? way.first : s, s.cell, way.steps + 1});
        });
    }
    return {};
}
template <class Accept>
std::optional<Way> nearest(const World& world, const BlockPos& here, std::size_t limit, Accept accept) {
    return nearest(world, here, limit, accept, [](const BlockPos&) { return false; });
}
// How many sides of a cell are closed, for a rest where there is no better shelter.
inline int walls(const World& world, const BlockPos& p) {
    int n = 0;
    for (int i = 0; i < 4; ++i) {
        const int x = p.x + (i == 0) - (i == 1), z = p.z + (i == 2) - (i == 3);
        n += !world.canWalkThrough({x, p.y, z}) || !world.canWalkThrough({x, p.y + 1, z});
    }
    return n;
}
inline sdk::Vec3 eyeIn(const BlockPos& cell) { return {cell.x + .5f, cell.y + 1.62f, cell.z + .5f}; }
// To within arm's length of `target`.
inline std::optional<Way> approach(const World& world, const BlockPos& here, const sdk::Vec3& target, bool careful = false) {
    return nearest(world, here, 400, [&](const BlockPos& cell) {
        const auto eye = eyeIn(cell);
        return std::hypot(eye.x - target.x, eye.y - target.y, eye.z - target.z) < kReach - .2f && clearLine(world, eye, target);
    }, [&](const BlockPos& cell) { return careful && ledge(world, cell); });
}
// To where a blow from `threat` throws the player onto firm ground, not past the monster itself.
inline std::optional<Way> firmGround(const World& world, const BlockPos& here, const sdk::Vec3& threat) {
    return nearest(world, here, 120, [&](const BlockPos& cell) { return !ledge(world, cell) && !thrownDown(world, cell, threat); },
                   [&](const BlockPos& cell) { return ledge(world, cell) || std::hypot(cell.x + .5f - threat.x, cell.z + .5f - threat.z) < 1.f; });
}
// Away from a creeper: far enough, or behind something.
inline std::optional<Way> escape(const World& world, const BlockPos& here, const sdk::Vec3& creeper) {
    const auto apart = [&](const BlockPos& cell) { return std::hypot(cell.x + .5f - creeper.x, cell.y - creeper.y, cell.z + .5f - creeper.z); };
    const float now = apart(here);
    return nearest(world, here, 700, [&](const BlockPos& cell) {
        return apart(cell) > kSafe || (apart(cell) > 4.5f && blockedLine(world, {creeper.x, creeper.y + 1.5f, creeper.z}, eyeIn(cell)));
    }, [&](const BlockPos& cell) { return apart(cell) < std::min(now, 3.f) - .4f; });
}
// To where no archer can see the player.
inline std::optional<Way> shelter(const World& world, const BlockPos& here, const std::vector<Threat>& seen, std::size_t limit = 100) {
    return nearest(world, here, limit, [&](const BlockPos& cell) {
        return std::none_of(seen.begin(), seen.end(), [&](const Threat& t) {
            if (!t.shoots) return false;
            const sdk::Vec3 bow{t.at.x, t.at.y + 1.5f, t.at.z};
            for (const float height : {.4f, 1.2f, 1.7f})
                if (!blockedLine(world, bow, {cell.x + .5f, cell.y + height, cell.z + .5f})) return true;
            return false;
        });
    });
}

}
