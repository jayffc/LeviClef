#include "Pathfinder.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <queue>
#include <tuple>
#include <utility>

#include "Settings.hpp"
#include "World.hpp"
#include "Terrain14.hpp"
#include "MovementClearance.hpp"

namespace levibatone::bot {

namespace {

// ActionCosts.java (baritone.api.pathing.movement), values verbatim.
constexpr double kWalkOneBlock = 20.0 / 4.317;
constexpr double kWalkOneInWater = 20.0 / 2.2;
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
};

struct MovementCandidate {
    PathEdge edge;
    double cost = kCostInf;
};

const Settings &settings() { return Settings::get(); }

// Each calculate() call observes terrain synchronously on the game thread. Adjacent
// A* edges share cells. Discard these observations before movement or the next plan.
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

    const World& live;
    const Pathfinder::Budget& rules;
    const bool allowBreak, allowDownward, verticalDig, parkour, sprint;
    const int maxFall;
    const double breakPenalty, jumpPenalty;

private:
    struct Cell {
        const void* block;
        World::Class klass;
    };
    mutable std::unordered_map<std::uint64_t, Cell> cells;
    const Cell& cell(const BlockPos& p) const {
        auto [entry, inserted] = cells.try_emplace(nodeKey(p));
        if (inserted) {
            const void* block = live.getBlock(p);
            entry->second = {block, live.classify(block)};
        }
        return entry->second;
    }
    static double penalty(const char* setting, double fallback) {
        const double value = settings().getDouble(setting, fallback);
        return std::isfinite(value) && value >= 0 ? value : fallback;
    }
};

double breakCost(const SearchTerrain& world, const BlockPos& pos) {
    if (!world.allowBreak) return kCostInf;
    if (world.rules.leavesOnly && !terrain14::leaves(terrain14::name(world, pos))) return kCostInf;
    if (!terrain14::diggable(world, pos)) return kCostInf;
    return 5.0 + world.breakPenalty; // diggable() only accepts natural terrain
}

World::Class classAt(const SearchTerrain& world, const BlockPos& pos) {
    const auto c = world.classify(pos);
    if (c == World::Class::Liquid && !(world.rules.allowShallowWater && shallowWater(world, pos)))
        return World::Class::Dangerous;
    return c;
}

// Cost to make `pos` passable: 0 when already passable, break cost when solid
// and breakable, COST_INF otherwise. Appends to toBreak when breaking.
double clearCost(const SearchTerrain &world, const BlockPos &pos, std::vector<BlockPos> &toBreak) {
    const World::Class klass = classAt(world, pos);
    if (klass == World::Class::Air || klass == World::Class::Liquid ||
        klass == World::Class::Passable || klass == World::Class::Climbable) {
        return 0.0;
    }
    if (klass == World::Class::Dangerous || klass == World::Class::Unknown) return kCostInf;
    const double cost = breakCost(world, pos);
    if (cost < kCostInf) toBreak.push_back(pos);
    return cost;
}

// Cost when `pos` must be a safe surface to stand on.
double standOnCost(const SearchTerrain &world, const BlockPos &pos) {
    return world.canWalkOn(pos) ? 0.0 : kCostInf;
}

bool dangerousAt(const SearchTerrain &world, const BlockPos &pos) {
    return classAt(world, pos) == World::Class::Dangerous;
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

    // Prefer clearance from hazards beside the path.
    if (dangerousAt(world, {dest.x + 1, dest.y, dest.z}) || dangerousAt(world, {dest.x - 1, dest.y, dest.z}) ||
        dangerousAt(world, {dest.x, dest.y, dest.z + 1}) || dangerousAt(world, {dest.x, dest.y, dest.z - 1})) {
        cost += 50.0;
    }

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
    cost += clearCost(world, {from.x, from.y + 2, from.z}, toBreak);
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
    double cost = clearCost(world, {dest.x, dest.y + 1, dest.z}, toBreak);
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
// A missing base is placed first; Bot commits one placement and replans.
MovementCandidate scaffoldAscend(const SearchTerrain& world,const BlockPos& from,int dx,int dz){
 MovementCandidate candidate;if(!world.rules.bridgeTerrain)return candidate;
 const BlockPos dest{from.x+dx,from.y+1,from.z+dz};
 const BlockPos step{dest.x,from.y,dest.z},base{dest.x,from.y-1,dest.z};
 const BlockPos support{from.x,from.y-1,from.z};
 if(!terrain14::fullSupport26(world,support)||!bodyCellOpen(world,dest,false)||
    !bodyCellOpen(world,{dest.x,dest.y+1,dest.z},false)||
    !bodyCellOpen(world,{from.x,from.y+2,from.z},false)||
    world.classify(step)!=World::Class::Air||terrain14::fluidAdjacent(world,step))return candidate;
 if(world.classify(base)==World::Class::Air){
  if(terrain14::fluidAdjacent(world,base))return candidate;
  bool landing=false;
  for(int d=1;d<=std::min(3,world.maxFall);++d){BlockPos p{base.x,base.y-d,base.z};
   if(terrain14::hazard(world,p))return candidate;
   if(terrain14::fullSupport26(world,p)){landing=true;break;}
  }
  if(!landing)return candidate;
  candidate.edge.toPlace.push_back({base,support,static_cast<std::uint8_t>(dx>0?5:dx<0?4:dz>0?3:2)});
 }else if(!terrain14::fullSupport26(world,base))return candidate;
 candidate.edge.toPlace.push_back({step,base,1});
 candidate.edge.dest=dest;candidate.edge.kind=PathEdge::Kind::Ascend;candidate.edge.jump=true;
 candidate.cost=candidate.edge.cost=kWalkOneBlock+kJumpOneBlock+22*candidate.edge.toPlace.size();
 return candidate;
}

MovementCandidate bridgeEdge(const SearchTerrain &world, const BlockPos &from, int dx, int dz) {
    MovementCandidate candidate;
    const double place = world.rules.bridgeTerrain ? 22.0 : kCostInf;
    if (place >= kCostInf) return candidate;
    const BlockPos dest{from.x + dx, from.y, from.z + dz};
    const BlockPos gap{dest.x, dest.y - 1, dest.z};
    if (classAt(world, gap) != World::Class::Air) return candidate;
    if (!terrain14::fullSupport26(world, {from.x, from.y-1, from.z})) return candidate;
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
    if (!safeLanding || terrain14::fluidAdjacent(world,gap) || terrain14::hazard(world,dest) || terrain14::hazard(world,{dest.x,dest.y+1,dest.z})) return candidate;

    const std::uint8_t face = dx > 0 ? 5 : dx < 0 ? 4 : dz > 0 ? 3 : 2;
    candidate.edge.dest = dest;
    candidate.edge.kind = PathEdge::Kind::Walk;
    candidate.edge.sneak = true;
    candidate.edge.toPlace.push_back(PlaceTask{gap, {from.x, from.y - 1, from.z}, face});
    candidate.cost = candidate.edge.cost = kWalkOneBlock + place;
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

void successors(const SearchTerrain &world, const BlockPos &pos, std::vector<MovementCandidate>& result) {
    static constexpr int kDirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    result.clear();

    for (const auto &[dx, dz] : kDirs) {
        MovementCandidate candidate = walkEdge(world, pos, dx, dz, false);
        if (candidate.cost < kCostInf) result.push_back(std::move(candidate));

        candidate = scaffoldAscend(world,pos,dx,dz);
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
        candidate = bridgeEdge(world, pos, dx, dz);
        if (candidate.cost < kCostInf) result.push_back(std::move(candidate));
    }

}

double heuristicWeight() {
    const double value = settings().getDouble("costHeuristic", 3.563);
    return std::isfinite(value) && value > 0 ? value : 3.563;
}

double goalHeuristic(const Goal& goal, const BlockPos& pos, double weight) {
    const double radius = (goal.type==Goal::Type::Near||goal.type==Goal::Type::NearXZ) ? std::max(0,goal.radius) : 0;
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
    }
    return false;
}

} // namespace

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

std::shared_ptr<const Path> Pathfinder::calculate(const BlockPos &start, const Goal &goal, const Budget &budget) {
    const double weight = heuristicWeight();
    const auto startTime = std::chrono::steady_clock::now();
    const auto elapsedMs = [&] {
        return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now() - startTime)
                                    .count());
    };

    const SearchTerrain world(budget);
    gLastStats = {};
    if (!world.getBlock(start)) return nullptr; // not in a loaded chunk

    std::unordered_map<std::uint64_t, NodeInfo> nodes;
    nodes.reserve(std::clamp(budget.maxNodes, 1, 4096));

    using QueueEntry = std::tuple<double, std::uint64_t, double>; // f, key, g at insertion
    std::priority_queue<QueueEntry, std::vector<QueueEntry>, std::greater<QueueEntry>> open;

    const std::uint64_t startKey = nodeKey(start);
    nodes[startKey] = NodeInfo{0.0, 0, PathEdge{}, false};
    double bestH = goalHeuristic(goal, start, weight);
    open.emplace(bestH, startKey, 0.0);

    std::uint64_t bestKey = startKey;
    int considered = 0;
    std::vector<MovementCandidate> candidates;
    candidates.reserve(24);
    const int failureTimeout = std::max(budget.failureTimeoutMs, budget.timeoutMs);
    while (!open.empty() && considered < budget.maxNodes) {
        const int elapsed = elapsedMs();
        if (elapsed >= failureTimeout || (bestKey != startKey && elapsed >= budget.timeoutMs)) break;

        const auto [f, key, currentG] = open.top();
        open.pop();
        if (currentG != nodes.at(key).g) continue; // Superseded entry uses no expansion budget.
        const BlockPos pos = keyPos(key);
        if (inGoal(goal, pos)) {
            bestKey = key;
            break;
        }
        ++considered;

        successors(world, pos, candidates);
        for (auto &candidate : candidates) {
            if(key==startKey && budget.avoidFirst && candidate.edge.dest==*budget.avoidFirst)continue;
            if(std::any_of(budget.avoidEdges.begin(),budget.avoidEdges.end(),[&](const auto& edge){
                return edge.first==pos&&edge.second==candidate.edge.dest;
            }))continue;
            auto protectedCell=[&](const BlockPos& p){return std::find(budget.protectedCells.begin(),budget.protectedCells.end(),p)!=budget.protectedCells.end();};
            if(std::any_of(candidate.edge.toBreak.begin(),candidate.edge.toBreak.end(),protectedCell)||
               std::any_of(candidate.edge.toPlace.begin(),candidate.edge.toPlace.end(),[&](const PlaceTask& p){return protectedCell(p.target);}))continue;
            const std::uint64_t nextKey = nodeKey(candidate.edge.dest);
            const double g = currentG + candidate.edge.cost;
            auto &next = nodes[nextKey];
            if (nextKey == startKey || (next.hasParent && next.g <= g)) continue;
            const double h = goalHeuristic(goal, candidate.edge.dest, weight);
            next.g = g;
            next.parent = key;
            next.edge = std::move(candidate.edge);
            next.hasParent = true;
            open.emplace(g + h, nextKey, g);
            // A validated frontier edge is usable even when the next expansion
            // exceeds the budget. Prefer a cheaper approach at equal distance.
            if (h < bestH || (h == bestH && g < nodes.at(bestKey).g)) {
                bestH = h;
                bestKey = nextKey;
            }
        }
    }

    auto path = std::make_shared<Path>();
    path->start = start;
    path->complete = inGoal(goal, keyPos(bestKey));
    path->allowShallowWater = budget.allowShallowWater;

    std::vector<std::uint64_t> chain;
    for (std::uint64_t key = bestKey; key != startKey;) {
        const auto it = nodes.find(key);
        if (it == nodes.end() || !it->second.hasParent) break;
        chain.push_back(key);
        key = it->second.parent;
    }
    std::reverse(chain.begin(), chain.end());
    path->edges.reserve(chain.size());
    double total = 0.0;
    for (const std::uint64_t key : chain) {
        auto& edge = nodes.at(key).edge;
        total += edge.cost;
        path->edges.push_back(std::move(edge));
    }
    path->cost = total;

    gLastStats = Stats{considered, !path->complete};
    return path;
}

}
