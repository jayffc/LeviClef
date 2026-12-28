#include "Pathfinder.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <queue>
#include <tuple>
#include <utility>

#include "DigCost.hpp"
#include "Settings.hpp"
#include "World.hpp"
#include "Terrain14.hpp"
#include "MovementClearance.hpp"
#include "Disposal.hpp"

namespace levibatone::bot {

namespace {

// ActionCosts.java (baritone.api.pathing.movement), values verbatim.
constexpr double kWalkOneBlock = 20.0 / 4.317;
constexpr double kWalkOneInWater = 20.0 / 2.2;
constexpr double kEnterWater = 40.0; // rather a few steps more on land
constexpr double kLadderUpOne = 20.0 / 2.35;
constexpr double kLadderDownOne = 20.0 / 3.0;
constexpr double kWalkOffBlock = kWalkOneBlock * 0.8;
constexpr double kCenterAfterFall = kWalkOneBlock - kWalkOffBlock;
constexpr double kCostInf = 1000000.0;

double fallNTicks(double distance) {
    if (distance <= 0.0) return 0.0;
    double remaining = distance;
    int tick = 1;
    while (true) {
        const double velocity = (std::pow(0.98, tick) - 1.0) * -3.92;
        if (velocity <= 0.0) return tick + remaining / 1e-9;
        if (remaining <= velocity) return tick + remaining / velocity;
        remaining -= velocity;
        tick++;
    }
}

const double kJumpOneBlock = fallNTicks(1.25) - fallNTicks(0.25);

constexpr int kMaxFall = 8;
const auto kFallCosts = [] {
    std::array<double, kMaxFall + 1> costs{};
    for (int blocks = 1; blocks <= kMaxFall; ++blocks) costs[blocks] = fallNTicks(blocks);
    return costs;
}();

double fallCost(int blocks) { return kFallCosts[blocks]; }

std::uint64_t nodeKey(const BlockPos &p) {
    // 26 bits x, 26 bits z, 12 bits y (centered on ±2048) — Baritone-style packing.
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(p.x) & 0x3FFFFFF) << 38)
         | (static_cast<std::uint64_t>(static_cast<std::uint32_t>(p.z) & 0x3FFFFFF) << 12)
         | static_cast<std::uint64_t>(static_cast<std::uint32_t>(p.y + 2048) & 0xFFF);
}

BlockPos keyPos(std::uint64_t key) {
    BlockPos p;
    p.x = static_cast<int>((key >> 38) & 0x3FFFFFF);
    if (p.x >= (1 << 25)) p.x -= (1 << 26);
    p.z = static_cast<int>((key >> 12) & 0x3FFFFFF);
    if (p.z >= (1 << 25)) p.z -= (1 << 26);
    p.y = static_cast<int>(key & 0xFFF) - 2048;
    return p;
}

struct NodeInfo {
    double g = 0.0;
    std::uint64_t parent = 0;
    PathEdge edge{};
    bool hasParent = false;
    signed char ledge = -1; // not looked at yet
    int placed = 0; // blocks put down on the way here
};

struct MovementCandidate {
    PathEdge edge;
    double cost = kCostInf;
};

const Settings &settings() { return Settings::get(); }

// Terrain is observed synchronously on the game thread and shared by adjacent A*
// edges. A search may span a few ticks, so movement always rechecks the live world.
class SearchTerrain {
public:
    explicit SearchTerrain(const Pathfinder::Budget& budget)
        : live(World::get()), rules(budget),
          allowBreak(budget.digTerrain && settings().getBool("allowBreak")),
          allowDownward(allowBreak && settings().getBool("allowDownward", true)),
          verticalDig(allowDownward && settings().getBool("v26VerticalDig", true)),
          parkour(settings().getBool("allowParkour", false)),
          sprint(settings().getBool("allowSprint")),
          maxFall(std::clamp(settings().getInt("maxFallHeightNoWater", 3), 0, kMaxFall)),
          breakPenalty(penalty("blockBreakAdditionalPenalty", 2.0)),
          jumpPenalty(penalty("jumpPenalty", 2.0)) {}

    const void* getBlock(const BlockPos& p) const { return cell(p).block; }
    World::Class classify(const BlockPos& p) const { return cell(p).klass; }
    bool canWalkOn(const BlockPos& p) const { return World::isSupportClass(classify(p)); }
    bool canWalkThrough(const BlockPos& p) const { return World::isPassableClass(classify(p)); }
    double breakCost(const BlockPos& p) const {
        const Cell& c = cell(p);
        if (c.breakCost < 0) // diggable() only accepts natural terrain
            c.breakCost = terrain14::diggable(*this, p) ? digTicks(terrain14::name(*this, p), rules.tools) + breakPenalty : kCostInf;
        return c.breakCost;
    }

    // Digging what comes down from above afterwards, one block after the other.
    double looseCost(const BlockPos& p) const {
        double cost = 0;
        for (int n = terrain14::looseAbove(*this, p); n > 0; --n)
            cost += digTicks(terrain14::name(*this, {p.x, p.y + n, p.z}), rules.tools) + terrain14::kSettleTicks;
        return cost;
    }

    const World& live;
    const Pathfinder::Budget& rules;
    const bool allowBreak, allowDownward, verticalDig, parkour, sprint;
    const int maxFall;
    const double breakPenalty, jumpPenalty;

private:
    struct Cell {
        const void* block;
        World::Class klass;
        mutable double breakCost = -1;
    };
    mutable std::unordered_map<std::uint64_t, Cell> cells;
    const Cell& cell(const BlockPos& p) const {
        auto [entry, inserted] = cells.try_emplace(nodeKey(p));
        if (inserted) {
            const void* block = live.getBlock(p);
            entry->second = Cell{block, live.classify(block)};
        }
        return entry->second;
    }
    static double penalty(const char* setting, double fallback) {
        const double value = settings().getDouble(setting, fallback);
        return std::isfinite(value) && value >= 0 ? value : fallback;
    }
};

double breakCost(const SearchTerrain& world, const BlockPos& pos) {
    return world.allowBreak ? world.breakCost(pos) : kCostInf;
}

World::Class classAt(const SearchTerrain& world, const BlockPos& pos) {
    const auto c = world.classify(pos);
    if (c == World::Class::Liquid && !(world.rules.allowShallowWater && shallowWater(world, pos)))
        return World::Class::Dangerous;
    return c;
}

// Cost to make `pos` passable: 0 when already passable, break cost when solid
// and breakable, COST_INF otherwise. Appends to toBreak when breaking.
// Nothing may come down on the player, who stands below when it is `overhead`.
double clearCost(const SearchTerrain &world, const BlockPos &pos, std::vector<BlockPos> &toBreak, bool overhead = false) {
    const World::Class klass = classAt(world, pos);
    if (klass == World::Class::Air || klass == World::Class::Liquid ||
        klass == World::Class::Passable || klass == World::Class::Climbable) {
        return 0.0;
    }
    if (klass == World::Class::Dangerous || klass == World::Class::Unknown) return kCostInf;
    const double cost = breakCost(world, pos);
    if (cost >= kCostInf) return kCostInf;
    const double loose = world.looseCost(pos);
    if (overhead && loose > 0) return kCostInf;
    // Count a loose column only once for two cells of an edge above each other.
    const BlockPos last = toBreak.empty() ? BlockPos{} : toBreak.back();
    const int apart = !toBreak.empty() && last.x == pos.x && last.z == pos.z ? pos.y - last.y : 0;
    toBreak.push_back(pos);
    if (apart == 1 && terrain14::falling(terrain14::name(world, pos))) return 0;
    return cost + (apart == -1 ? 0 : loose);
}

// Cost when `pos` must be a safe surface to stand on.
double standOnCost(const SearchTerrain &world, const BlockPos &pos) {
    return world.canWalkOn(pos) ? 0.0 : kCostInf;
}

// Prefer clearance from hazards beside the path. Falling into water is only a delay.
double besideCost(const SearchTerrain &world, const BlockPos &pos) {
    double cost = 0;
    for (const BlockPos d : {BlockPos{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}}) {
        const auto c = world.classify({pos.x + d.x, pos.y, pos.z + d.z});
        cost = std::max(cost, c == World::Class::Dangerous ? 50. : c == World::Class::Liquid ? 2. : 0.);
    }
    return cost;
}

MovementCandidate walkEdge(const SearchTerrain &world, const BlockPos &from, int dx, int dz, bool diagonal) {
    MovementCandidate candidate;
    const BlockPos dest{from.x + dx, from.y, from.z + dz};
    const BlockPos below{dest.x, dest.y - 1, dest.z};
    std::vector<BlockPos> toBreak;

    if (!world.canWalkOn(below)) return candidate;

    double cost = clearCost(world, dest, toBreak);
    if (cost >= kCostInf) return candidate;
    cost += clearCost(world, {dest.x, dest.y + 1, dest.z}, toBreak);
    if (cost >= kCostInf) return candidate;

    if (diagonal && !toBreak.empty()) return candidate;
    if (diagonal) {
        cost += clearCost(world,{from.x+dx,from.y+1,from.z},toBreak);
        cost += clearCost(world,{from.x,from.y+1,from.z+dz},toBreak);
        if(cost>=kCostInf||!toBreak.empty())return candidate;
        // Both orthogonal body columns must already be open for a diagonal.
        cost += clearCost(world, {from.x + dx, from.y, from.z}, toBreak);
        if (cost >= kCostInf) return candidate;
        cost += clearCost(world, {from.x, from.y, from.z + dz}, toBreak);
        if (cost >= kCostInf || !toBreak.empty()) return candidate;
    }

    const World::Class feetClass = classAt(world, dest);
    const double unitCost = feetClass == World::Class::Liquid ? kWalkOneInWater : kWalkOneBlock;
    cost += diagonal ? unitCost * std::sqrt(2.0) : unitCost;
    cost += besideCost(world, dest);

    candidate.edge.dest = dest;
    candidate.edge.kind = diagonal ? PathEdge::Kind::Diagonal : PathEdge::Kind::Walk;
    candidate.edge.toBreak = std::move(toBreak);
    candidate.cost = candidate.edge.cost = cost;
    return candidate;
}

MovementCandidate ascendEdge(const SearchTerrain &world, const BlockPos &from, int dx, int dz) {
    MovementCandidate candidate;
    const BlockPos dest{from.x + dx, from.y + 1, from.z + dz};
    const BlockPos stepOn{dest.x, dest.y - 1, dest.z};
    std::vector<BlockPos> toBreak;

    if (standOnCost(world, stepOn) >= kCostInf) return candidate;

    double cost = clearCost(world, dest, toBreak);
    if (cost >= kCostInf) return candidate;
    cost += clearCost(world, {dest.x, dest.y + 1, dest.z}, toBreak);
    if (cost >= kCostInf) return candidate;
    // Jump arc needs headroom above the current head block.
    cost += clearCost(world, {from.x, from.y + 2, from.z}, toBreak, true);
    if (cost >= kCostInf) return candidate;

    cost += kWalkOneBlock + kJumpOneBlock + world.jumpPenalty;

    candidate.edge.dest = dest;
    candidate.edge.kind = PathEdge::Kind::Ascend;
    candidate.edge.jump = true;
    candidate.edge.toBreak = std::move(toBreak);
    candidate.cost = candidate.edge.cost = cost;
    return candidate;
}

MovementCandidate descendEdge(const SearchTerrain &world, const BlockPos &from, int dx, int dz, int maxFall) {
    MovementCandidate candidate;
    if(terrain14::hazard(world,{from.x+dx,from.y,from.z+dz})||
       terrain14::hazard(world,{from.x+dx,from.y+1,from.z+dz}))return candidate;
    // A deeper block cannot provide a landing within the configured fall limit.
    for (int n = 1; n <= maxFall + 1; ++n) {
        const World::Class klass = classAt(world, {from.x + dx, from.y - n, from.z + dz});
        if (klass == World::Class::Unknown || klass == World::Class::Dangerous) return candidate;
        if (klass == World::Class::Liquid) {
            if (n != 1 || maxFall < 1 ||
                !world.canWalkThrough({from.x+dx,from.y,from.z+dz}) ||
                !world.canWalkThrough({from.x+dx,from.y+1,from.z+dz})) return candidate;
            candidate.edge.dest = {from.x + dx, from.y - n, from.z + dz};
            candidate.edge.kind = PathEdge::Kind::Descend;
            candidate.cost = candidate.edge.cost = kWalkOffBlock + fallCost(n) + kWalkOneInWater;
            return candidate;
        }
        if (klass == World::Class::Solid || klass == World::Class::Unbreakable) {
            const int landing = n - 1; // feet one above this block
            if (landing < 1 || landing > maxFall) return candidate;
            const BlockPos dest{from.x + dx, from.y - landing, from.z + dz};
            std::vector<BlockPos> toBreak;
            // Clear the entire swept column, including the entrance at head height.
            double cost=0;
            for(int y=from.y+1;y>=dest.y;--y){
                cost+=clearCost(world,{dest.x,y,dest.z},toBreak);
                if(cost>=kCostInf)return candidate;
            }
            const World::Class ground = classAt(world, {dest.x, dest.y - 1, dest.z});
            if (ground != World::Class::Solid && ground != World::Class::Unbreakable) return candidate;
            candidate.edge.dest = dest;
            candidate.edge.kind = PathEdge::Kind::Descend;
            candidate.edge.toBreak = std::move(toBreak);
            candidate.cost = candidate.edge.cost = cost + kWalkOffBlock + fallCost(landing) + kCenterAfterFall;
            return candidate;
        }
        // Air / Passable / Climbable: keep falling.
    }
    return candidate;
}

MovementCandidate stairDown14(const SearchTerrain& world,const BlockPos& from,int dx,int dz){
    MovementCandidate c;if(!world.allowDownward)return c;
    const BlockPos dest{from.x+dx,from.y-1,from.z+dz};
    if(!world.canWalkOn({dest.x,dest.y-1,dest.z}))return c;
    std::vector<BlockPos> clear;double cost=0;
    for(int h=2;h>=0;--h){BlockPos p{dest.x,dest.y+h,dest.z};
        auto cl=world.classify(p);if(cl==World::Class::Liquid||cl==World::Class::Dangerous||cl==World::Class::Unknown)return c;
        cost+=clearCost(world,p,clear);if(cost>=kCostInf)return c;
    }
    if(clear.empty())return c;
    c.edge.dest=dest;c.edge.kind=PathEdge::Kind::Descend;c.edge.toBreak=std::move(clear);
    c.cost=c.edge.cost=cost+kWalkOneBlock+fallCost(1);return c;
}
MovementCandidate mineDownEdge(const SearchTerrain &world, const BlockPos &from) {
    MovementCandidate candidate;
    if(!world.verticalDig)return candidate;
    const BlockPos dest{from.x,from.y-1,from.z};
    if(!terrain14::safeVertical26(world,from,dest))return candidate;
    const double cost=breakCost(world,dest);
    if(cost>=kCostInf)return candidate;
    candidate.edge.dest=dest;candidate.edge.kind=PathEdge::Kind::Descend;
    candidate.edge.toBreak.push_back(dest);
    // Prefer a staircase when comparable; retain vertical descent when useful.
    candidate.cost=candidate.edge.cost=cost+fallCost(1)+kCenterAfterFall+8.0;
    return candidate;
}

MovementCandidate ladderUpEdge(const SearchTerrain &world, const BlockPos &from) {
    MovementCandidate candidate;
    const BlockPos dest{from.x, from.y + 1, from.z};
    if (world.classify(dest) != World::Class::Climbable) return candidate;
    if (world.classify(from) != World::Class::Climbable) return candidate;
    std::vector<BlockPos> toBreak;
    double cost = clearCost(world, {dest.x, dest.y + 1, dest.z}, toBreak, true);
    if (cost >= kCostInf) return candidate;
    cost += kLadderUpOne;
    candidate.edge.dest = dest;
    candidate.edge.kind = PathEdge::Kind::Climb;
    candidate.edge.toBreak = std::move(toBreak);
    candidate.cost = candidate.edge.cost = cost;
    return candidate;
}

MovementCandidate ladderDownEdge(const SearchTerrain &world, const BlockPos &from) {
    MovementCandidate candidate;
    const BlockPos dest{from.x, from.y - 1, from.z};
    if (world.classify(dest) != World::Class::Climbable) return candidate;
    candidate.edge.dest = dest;
    candidate.edge.kind = PathEdge::Kind::Climb;
    candidate.cost = candidate.edge.cost = kLadderDownOne;
    return candidate;
}

// Build an adjacent step from a supported face, never underneath the player.
// A missing base is placed first; Bot commits one placement at a time. With
// `floored`, an earlier step of the same route puts the block underfoot there.
MovementCandidate scaffoldAscend(const SearchTerrain& world,const BlockPos& from,int dx,int dz,bool floored){
 MovementCandidate candidate;if(!world.rules.bridgeTerrain)return candidate;
 const BlockPos dest{from.x+dx,from.y+1,from.z+dz};
 const BlockPos step{dest.x,from.y,dest.z},base{dest.x,from.y-1,dest.z};
 const BlockPos support{from.x,from.y-1,from.z};
 if((!floored&&!terrain14::fullSupport26(world,support))||!bodyCellOpen(world,dest,false)||
    !bodyCellOpen(world,{dest.x,dest.y+1,dest.z},false)||
    !bodyCellOpen(world,{from.x,from.y+2,from.z},false)||
    world.classify(step)!=World::Class::Air||terrain14::fluidAdjacent(world,step))return candidate;
 if(world.classify(base)==World::Class::Air){
  if(terrain14::fluidAdjacent(world,base))return candidate;
  bool landing=false;
  for(int d=1;d<=std::min(3,world.maxFall);++d){BlockPos p{base.x,base.y-d,base.z};
   if(terrain14::hazard(world,p)){if(world.rules.deepBridges)break;return candidate;}
   if(terrain14::fullSupport26(world,p)){landing=true;break;}
  }
  if(!landing&&!world.rules.deepBridges)return candidate;
  candidate.edge.toPlace.push_back({base,support,static_cast<std::uint8_t>(dx>0?5:dx<0?4:dz>0?3:2)});
 }else if(!terrain14::fullSupport26(world,base))return candidate;
 candidate.edge.toPlace.push_back({step,base,1});
 candidate.edge.dest=dest;candidate.edge.kind=PathEdge::Kind::Ascend;candidate.edge.jump=true;
 candidate.cost=candidate.edge.cost=kWalkOneBlock+kJumpOneBlock+22*candidate.edge.toPlace.size();
 return candidate;
}

MovementCandidate bridgeEdge(const SearchTerrain &world, const BlockPos &from, int dx, int dz, bool floored) {
    MovementCandidate candidate;
    const double place = world.rules.bridgeTerrain ? 22.0 : kCostInf;
    if (place >= kCostInf) return candidate;
    const BlockPos dest{from.x + dx, from.y, from.z + dz};
    const BlockPos gap{dest.x, dest.y - 1, dest.z};
    if (classAt(world, gap) != World::Class::Air) return candidate;
    if (!floored && !terrain14::fullSupport26(world, {from.x, from.y-1, from.z})) return candidate;
    // dest feet/head must already be passable (bridging is for open gaps).
    if (!world.canWalkThrough(dest)) return candidate;
    if (!world.canWalkThrough({dest.x, dest.y + 1, dest.z})) return candidate;
    // Verify the emergency landing against the configured dry fall limit.
    bool safeLanding = false;
    for (int d = 1; d <= world.maxFall; ++d) {
        const World::Class klass = classAt(world, {gap.x, gap.y - d, gap.z});
        if (klass == World::Class::Solid || klass == World::Class::Unbreakable) { safeLanding = true; break; }
        if (klass != World::Class::Air && klass != World::Class::Passable) break;
    }
    if ((!safeLanding && !world.rules.deepBridges) || terrain14::fluidAdjacent(world,gap) || terrain14::hazard(world,dest) || terrain14::hazard(world,{dest.x,dest.y+1,dest.z})) return candidate;

    const std::uint8_t face = dx > 0 ? 5 : dx < 0 ? 4 : dz > 0 ? 3 : 2;
    candidate.edge.dest = dest;
    candidate.edge.kind = PathEdge::Kind::Walk;
    candidate.edge.sneak = true;
    candidate.edge.toPlace.push_back(PlaceTask{gap, {from.x, from.y - 1, from.z}, face});
    candidate.cost = candidate.edge.cost = kWalkOneBlock + place + (safeLanding ? 0 : 12);
    return candidate;
}

MovementCandidate parkourEdge(const SearchTerrain &world, const BlockPos &from, int dx, int dz, bool sprint) {
    MovementCandidate candidate;
    if (!world.parkour) return candidate;

    const int maxLen = sprint ? 4 : 3;
    for (int len = 2; len <= maxLen; ++len) {
        const BlockPos dest{from.x + dx * len, from.y, from.z + dz * len};
        const BlockPos landing{dest.x, dest.y - 1, dest.z};
        if (!world.canWalkOn(landing) || !gapClear(world, from, dest)) continue;
        const double cost = kJumpOneBlock + world.jumpPenalty + (20.0 / 5.612) * (len + 1);
        candidate.edge.dest = dest;
        candidate.edge.kind = PathEdge::Kind::Walk;
        candidate.edge.jump = true;
        candidate.cost = candidate.edge.cost = cost;
        return candidate; // first supported landing
    }
    return candidate;
}

constexpr int kDirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

void offerWater(const SearchTerrain &world, const BlockPos &from, const BlockPos &dest, PathEdge::Kind kind,
                PathEdge::Water water, double cost, std::vector<MovementCandidate>& result) {
    MovementCandidate candidate;
    candidate.edge.dest = dest;
    candidate.edge.kind = kind;
    candidate.edge.water = water;
    candidate.cost = candidate.edge.cost = cost;
    if (swim::clear(world, from, candidate.edge)) result.push_back(std::move(candidate));
}

// Afloat: on along the surface, or out onto a bank.
void swimEdges(const SearchTerrain &world, const BlockPos &from, std::vector<MovementCandidate>& result) {
    using enum PathEdge::Water;
    for (const auto &[dx, dz] : kDirs) {
        const BlockPos level{from.x + dx, from.y, from.z + dz};
        offerWater(world, from, level, PathEdge::Kind::Walk, Swim, kWalkOneInWater, result);
        offerWater(world, from, level, PathEdge::Kind::Walk, Leave, kWalkOneInWater, result);
        offerWater(world, from, {level.x, level.y + 1, level.z}, PathEdge::Kind::Ascend, Leave, kWalkOneInWater + kJumpOneBlock, result);
    }
    for (int dx : {-1, 1}) for (int dz : {-1, 1})
        offerWater(world, from, {from.x + dx, from.y, from.z + dz}, PathEdge::Kind::Diagonal, Swim, kWalkOneInWater * std::sqrt(2.0), result);
}

void enterWaterEdges(const SearchTerrain &world, const BlockPos &from, std::vector<MovementCandidate>& result) {
    for (const auto &[dx, dz] : kDirs) for (int drop = 0; drop <= world.maxFall; ++drop) {
        const BlockPos dest{from.x + dx, from.y - drop, from.z + dz};
        if (world.classify(dest) == World::Class::Liquid)
            offerWater(world, from, dest, drop ? PathEdge::Kind::Descend : PathEdge::Kind::Walk, PathEdge::Water::Swim,
                       kEnterWater + kWalkOneInWater + (drop ? fallCost(drop) : 0), result);
        else if (swim::open(world, dest)) continue;
        break;
    }
}

void successors(const SearchTerrain &world, const BlockPos &pos, bool floored, std::vector<MovementCandidate>& result) {
    result.clear();
    if (swim::floats(world, pos)) return swimEdges(world, pos, result);
    if (world.rules.swim != Pathfinder::Swim::Never) enterWaterEdges(world, pos, result);

    for (const auto &[dx, dz] : kDirs) {
        MovementCandidate candidate = walkEdge(world, pos, dx, dz, false);
        if (candidate.cost < kCostInf) result.push_back(std::move(candidate));

        candidate = scaffoldAscend(world,pos,dx,dz,floored);
        if(candidate.cost<kCostInf)result.push_back(std::move(candidate));

        candidate = ascendEdge(world, pos, dx, dz);
        if (candidate.cost < kCostInf) result.push_back(std::move(candidate));

        candidate = descendEdge(world, pos, dx, dz, world.maxFall);
        if (candidate.cost < kCostInf) result.push_back(std::move(candidate));
        candidate = stairDown14(world,pos,dx,dz);
        if (candidate.cost < kCostInf) result.push_back(std::move(candidate));

        candidate = parkourEdge(world, pos, dx, dz, world.sprint);
        if (candidate.cost < kCostInf) result.push_back(std::move(candidate));
    }

    for (int dx : {-1, 1}) for (int dz : {-1, 1}) {
        auto diagonal = walkEdge(world, pos, dx, dz, true);
        if (diagonal.cost < kCostInf)
            result.push_back(std::move(diagonal));
    }
    MovementCandidate candidate = mineDownEdge(world, pos);
    if (candidate.cost < kCostInf) result.push_back(std::move(candidate));

    candidate = ladderUpEdge(world, pos);
    if (candidate.cost < kCostInf) result.push_back(std::move(candidate));

    candidate = ladderDownEdge(world, pos);
    if (candidate.cost < kCostInf) result.push_back(std::move(candidate));

    for (const auto &[dx, dz] : kDirs) {
        candidate = bridgeEdge(world, pos, dx, dz, floored);
        if (candidate.cost < kCostInf) result.push_back(std::move(candidate));
    }

}

double heuristicWeight() {
    const double value = settings().getDouble("costHeuristic", 3.563);
    return std::isfinite(value) && value > 0 ? value : 3.563;
}

double goalHeuristic(const Goal& goal, const BlockPos& pos, double weight) {
    if (goal.type == Goal::Type::Land) return 0;
    if (goal.type == Goal::Type::AnyNear) {
        double least = kCostInf;
        for (const auto &c : goal.cells) least = std::min(least, goalHeuristic({Goal::Type::Near, c.x, c.y, c.z, goal.radius, {}}, pos, weight));
        return least;
    }
    if (goal.type == Goal::Type::Away) return weight * std::max(0., goal.radius - std::hypot(double(pos.x) - goal.x, double(pos.z) - goal.z));
    const double radius = (goal.type==Goal::Type::Near||goal.type==Goal::Type::NearXZ||goal.type==Goal::Type::Any) ? std::max(0,goal.radius) : 0;
    const double dx = std::max(0.0, std::abs(double(pos.x) - goal.x) - radius);
    const double dz = std::max(0.0, std::abs(double(pos.z) - goal.z) - radius);
    const double horizontal = weight * (std::max(dx, dz) + (std::sqrt(2.0) - 1) * std::min(dx, dz));
    if (goal.type==Goal::Type::XZ||goal.type==Goal::Type::NearXZ)return horizontal;
    // Steps and falls cover horizontal and vertical distance simultaneously.
    const double above = double(pos.y) - goal.y;
    const double dy = std::max(0.0, std::abs(above) - radius);
    const double vertical = dy * (above > 0 ? std::min(weight, 1.0) : weight);
    return std::max(horizontal, vertical);
}

bool inGoal(const Goal &goal, const BlockPos &pos) {
    switch (goal.type) {
    case Goal::Type::Block:
        return pos.x == goal.x && pos.y == goal.y && pos.z == goal.z;
    case Goal::Type::XZ:
        return pos.x == goal.x && pos.z == goal.z;
    case Goal::Type::Near:
    case Goal::Type::NearXZ:
        return std::abs(double(pos.x)-goal.x)<=goal.radius && std::abs(double(pos.z)-goal.z)<=goal.radius &&
               (goal.type==Goal::Type::NearXZ||std::abs(double(pos.y)-goal.y)<=goal.radius);
    case Goal::Type::Any:
        return std::find(goal.cells.begin(), goal.cells.end(), pos) != goal.cells.end();
    case Goal::Type::AnyNear:
        return std::any_of(goal.cells.begin(), goal.cells.end(), [&](const BlockPos &c) {
            return std::abs(pos.x - c.x) <= goal.radius && std::abs(pos.y - c.y) <= goal.radius && std::abs(pos.z - c.z) <= goal.radius;
        });
    case Goal::Type::Away:
        return std::hypot(double(pos.x) - goal.x, double(pos.z) - goal.z) >= goal.radius;
    case Goal::Type::Land:
        return true; // The search itself refuses to end afloat.
    }
    return false;
}

} // namespace

Goal Goal::any(const BlockPos &around, std::vector<BlockPos> cells) {
    Goal goal{Type::Any, around.x, around.y, around.z, 0, {}};
    for (const auto &p : cells)
        goal.radius = std::max({goal.radius, std::abs(p.x - around.x), std::abs(p.y - around.y), std::abs(p.z - around.z)});
    goal.cells = std::move(cells);
    return goal;
}

Goal Goal::anyNear(std::vector<BlockPos> cells) {
    Goal goal{Type::AnyNear, cells.front().x, cells.front().y, cells.front().z, 1, {}};
    goal.cells = std::move(cells);
    return goal;
}

BlockPos Goal::closest(const BlockPos &pos) const {
    if (cells.empty()) return {x, y, z};
    const auto apart = [&](const BlockPos &c) {
        const double dx = c.x - pos.x, dy = c.y - pos.y, dz = c.z - pos.z;
        return dx * dx + dy * dy + dz * dz;
    };
    return *std::min_element(cells.begin(), cells.end(), [&](const auto &a, const auto &b) { return apart(a) < apart(b); });
}

bool Goal::isInGoal(const BlockPos &pos) const { return inGoal(*this, pos); }

double Goal::heuristic(const BlockPos &pos) const { return goalHeuristic(*this, pos, heuristicWeight()); }

std::shared_ptr<const Path> Path::prefix(std::size_t length) const {
    auto result = std::make_shared<Path>();
    length = std::min(length, edges.size());
    result->start = start;
    result->allowShallowWater = allowShallowWater;
    result->complete = complete && length == edges.size();
    result->edges.assign(edges.begin(), edges.begin() + length);
    for (const auto& edge : result->edges) result->cost += edge.cost;
    return result;
}

namespace { thread_local Pathfinder::Stats gLastStats; }
Pathfinder::Stats Pathfinder::lastStats() { return gLastStats; }

struct Pathfinder::Search::State {
    using QueueEntry = std::tuple<double, std::uint64_t, double>; // f, key, g at insertion

    State(const BlockPos& from, const Goal& to, const Budget& limits)
        : start(from), goal(to), budget(limits), weight(heuristicWeight() * std::clamp(limits.greed, 1.0, 16.0)), world(budget),
          startKey(nodeKey(from)) {
        startH = goalHeuristic(goal, start, weight);
        best.fill({startH, startKey});
        loaded = world.getBlock(start) != nullptr;
        if (!loaded) return;
        nodes.reserve(std::clamp(budget.maxNodes, 1, 4096));
        nodes[startKey] = NodeInfo{};
        candidates.reserve(24);
        open.emplace(startH, startKey, 0.0);
    }

    // Expands at most one node. Returns true when no more work is possible.
    bool advance() {
        if (finished) return true;
        if (open.empty() || considered >= budget.maxNodes) return finished = true;
        const auto [f, key, currentG] = open.top();
        open.pop();
        if (currentG != nodes.at(key).g) return false; // Superseded entry uses no expansion budget.
        const BlockPos pos = keyPos(key);
        if (inGoal(goal, pos) && mayEnd(pos)) {
            goalKey = key;
            return finished = true;
        }
        ++considered;

        const NodeInfo& here = nodes.at(key);
        const bool floored = here.hasParent && std::any_of(here.edge.toPlace.begin(), here.edge.toPlace.end(),
            [&](const PlaceTask& p) { return p.target == BlockPos{pos.x, pos.y - 1, pos.z}; });
        const int placed = here.placed;
        successors(world, pos, floored, candidates);
        for (auto &candidate : candidates) {
            const auto& edge = candidate.edge;
            const int blocks = placed + static_cast<int>(edge.toPlace.size());
            if (!edge.toPlace.empty() && blocks > budget.blocks) continue;
            if (key == startKey && budget.avoidFirst && edge.dest == *budget.avoidFirst) continue;
            if (std::any_of(budget.avoidEdges.begin(), budget.avoidEdges.end(), [&](const auto& avoided) {
                    return avoided.first == pos && avoided.second == candidate.edge.dest;
                })) continue;
            auto protectedCell = [&](const BlockPos& p) {
                return std::find(budget.protectedCells.begin(), budget.protectedCells.end(), p) != budget.protectedCells.end();
            };
            if (std::any_of(edge.toBreak.begin(), edge.toBreak.end(), protectedCell) ||
                (budget.keep && std::any_of(edge.toBreak.begin(), edge.toBreak.end(), budget.keep)) ||
                std::any_of(edge.toPlace.begin(), edge.toPlace.end(),
                            [&](const PlaceTask& p) { return protectedCell(p.target); })) continue;
            const std::uint64_t nextKey = nodeKey(edge.dest);
            auto &next = nodes[nextKey];
            double g = currentG + edge.cost;
            if (nextKey == startKey || (next.hasParent && next.g <= g)) continue;
            g += unwelcome(edge.dest);
            if (budget.ledges > 0) {
                if (next.ledge < 0) next.ledge = ledge(edge.dest);
                if (next.ledge) g += budget.ledges;
            }
            if (next.hasParent && next.g <= g) continue;
            const double h = goalHeuristic(goal, edge.dest, weight);
            next.g = g;
            next.placed = blocks;
            next.parent = key;
            next.edge = std::move(candidate.edge);
            next.hasParent = true;
            open.emplace(g + h, nextKey, g);
            // A validated frontier edge is usable even when the next expansion
            // exceeds the budget.
            if (next.edge.water == PathEdge::Water::Swim && budget.swim != Swim::Float) continue;
            for (std::size_t i = 0; i < best.size(); ++i)
                if (const double score = h + g / kPatience[i]; score < best[i].score) best[i] = {score, nextKey};
        }
        return false;
    }

    // What a step to a place to keep away from costs on top, most in its middle:
    // a route goes around it, and one that begins there leaves it the short way.
    double unwelcome(const BlockPos& pos) const {
        double extra = 0;
        for (const auto& [at, radius, wall] : budget.shun) {
            if (!radius) { if (disposal::reaches(pos, at)) extra += wall; continue; }
            const double x = pos.x - at.x, y = pos.y - at.y, z = pos.z - at.z;
            if (const double away = std::sqrt(x * x + y * y + z * z); away < radius) extra += wall + (1 - away / radius) * 40;
        }
        return extra;
    }

    // One push there and it is a long way down, or into lava.
    bool ledge(const BlockPos& pos) const {
        return std::any_of(std::begin(kDirs), std::end(kDirs), [&](const auto& side) {
            for (int down = 0; down < 4; ++down)
                if (world.canWalkOn({pos.x + side[0], pos.y - down, pos.z + side[1]})) return false;
            return true;
        });
    }

    // Nobody digs, builds or picks things up while afloat.
    bool mayEnd(const BlockPos& pos) const { return budget.swim == Swim::Float || !swim::floats(world, pos); }

    const BlockPos start;
    const Goal goal;
    const Budget budget; // SearchTerrain refers to this copy.
    const double weight;
    const SearchTerrain world;
    const std::uint64_t startKey;
    std::optional<std::uint64_t> goalKey;
    double startH = 0;
    // The most promising end of an unfinished route, from thrifty to headlong
    // (Baritone's coefficients). The nearest cell alone would lead straight into
    // a wall that is expensive to dig.
    static constexpr std::array<double, 8> kPatience{1.5, 2, 2.5, 3, 4, 5, 10, 1e9};
    struct End { double score; std::uint64_t key; };
    std::array<End, kPatience.size()> best;
    std::uint64_t end() const {
        if (goalKey) return *goalKey;
        for (const End& e : best) {
            const BlockPos p = keyPos(e.key);
            const double dx = p.x - start.x, dy = p.y - start.y, dz = p.z - start.z;
            if (dx * dx + dy * dy + dz * dz >= 25) return e.key;
        }
        return best.back().key;
    }
    bool loaded = false, finished = false;
    int considered = 0;
    std::unordered_map<std::uint64_t, NodeInfo> nodes;
    std::priority_queue<QueueEntry, std::vector<QueueEntry>, std::greater<QueueEntry>> open;
    std::vector<MovementCandidate> candidates;
};

Pathfinder::Search::Search(const BlockPos& start, const Goal& goal, const Budget& budget)
    : mState(std::make_unique<State>(start, goal, budget)) {}
Pathfinder::Search::~Search() = default;

bool Pathfinder::Search::loaded() const { return mState->loaded; }
int Pathfinder::Search::nodesConsidered() const { return mState->considered; }
bool Pathfinder::Search::foundStep() const { return mState->end() != mState->startKey; }
double Pathfinder::Search::blocksGained() const {
    const State& s = *mState;
    return (s.startH - goalHeuristic(s.goal, keyPos(s.end()), s.weight)) / s.weight;
}

bool Pathfinder::Search::run(int nodeLimit, int milliseconds) {
    if (!mState->loaded) return true;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
    while (mState->considered < nodeLimit) {
        if (std::chrono::steady_clock::now() >= deadline) break;
        if (mState->advance()) return true;
    }
    return mState->finished;
}

std::shared_ptr<const Path> Pathfinder::Search::result() const {
    const State& s = *mState;
    if (!s.loaded) return nullptr;
    auto path = std::make_shared<Path>();
    path->start = s.start;
    const std::uint64_t end = s.end();
    path->complete = inGoal(s.goal, keyPos(end));
    path->allowShallowWater = s.budget.allowShallowWater;
    for (std::uint64_t key = end; key != s.startKey;) {
        const auto it = s.nodes.find(key);
        if (it == s.nodes.end() || !it->second.hasParent) break;
        path->edges.push_back(it->second.edge);
        key = it->second.parent;
    }
    std::reverse(path->edges.begin(), path->edges.end());
    for (const auto& edge : path->edges) path->cost += edge.cost;
    gLastStats = Stats{s.considered, !path->complete};
    return path;
}

std::shared_ptr<const Path> Pathfinder::calculate(const BlockPos &start, const Goal &goal, const Budget &budget) {
    const auto startTime = std::chrono::steady_clock::now();
    gLastStats = {};
    Search search(start, goal, budget);
    if (!search.loaded()) return nullptr; // not in a loaded chunk
    const int failureTimeout = std::max(budget.failureTimeoutMs, budget.timeoutMs);
    while (true) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - startTime).count();
        if (elapsed >= failureTimeout || (search.foundStep() && elapsed >= budget.timeoutMs)) break;
        if (search.mState->advance()) break;
    }
    return search.result();
}

}
