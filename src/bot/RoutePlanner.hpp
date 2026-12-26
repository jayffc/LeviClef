#pragma once
#include <algorithm>
#include <memory>
#include <optional>
#include <utility>
#include "MovementClearance.hpp"
#include "Pathfinder.hpp"

namespace levibatone::bot {

// Keeps one route between requests. Planning again after every few steps made
// the bot forget a detour as soon as it started walking it.
class RoutePlanner {
public:
    enum class Status { Searching, Ready, NoRoute };
    struct Result {
        Status status = Status::NoRoute;
        std::shared_ptr<const Path> path{};
        int nodes = 0;
        bool reused = false;
    };

    static constexpr int kQuickNodes = 512;    // enough for open ground
    static constexpr double kUsefulGain = 8.0; // blocks; below this, look for a detour
    static constexpr int kMaxSearchTicks = 100;
    static constexpr double kEager = 3.0;

    void clear() { mSearch.reset(); mPlan.reset(); mGoal.reset(); mSearchTicks = 0; mEager = false; }
    bool searching() const { return mSearch != nullptr; }

    // Call once per tick. budget.maxNodes is the total for the detour search.
    Result next(const BlockPos& start, const Goal& goal, const Pathfinder::Budget& budget, int sliceMs) {
        if (!mGoal || !sameRequest(goal, budget)) {
            clear();
            mGoal = goal;
            mBudget = budget;
        }
        if (mPlan) {
            if (auto rest = remaining(start)) return {Status::Ready, std::move(rest), 0, true};
            mPlan.reset();
        }
        if (mSearch && start != mSearchStart) mSearch.reset();
        if (!mSearch) {
            auto wanted = budget;
            if (mEager) wanted.greed = std::max(wanted.greed, kEager);
            mSearch = std::make_unique<Pathfinder::Search>(start, goal, wanted);
            mSearchStart = start;
            mSearchTicks = 0;
            if (!mSearch->loaded()) { mSearch.reset(); return {}; }
        }
        bool done = mSearchTicks++ >= kMaxSearchTicks;
        if (!done && mSearch->nodesConsidered() < kQuickNodes) {
            done = mSearch->run(kQuickNodes, sliceMs);
            // Far goals: walk a clearly useful part now and plan the rest there.
            if (!done && mSearch->nodesConsidered() >= kQuickNodes)
                done = mSearch->blocksGained() >= kUsefulGain;
        } else if (!done) {
            done = mSearch->run(budget.maxNodes, sliceMs) || mSearch->nodesConsidered() >= budget.maxNodes;
        }
        const int nodes = mSearch->nodesConsidered();
        if (!done) return {Status::Searching, nullptr, nodes};
        const double gained = mSearch->blocksGained();
        auto path = mSearch->result();
        mSearch.reset();
        // The best way is too far to find: from here on any way will do.
        if (!mEager && budget.greed < kEager && nodes >= budget.maxNodes && gained < kUsefulGain && !(path && path->complete)) {
            mEager = true;
            return {Status::Searching, nullptr, nodes};
        }
        if (!path || path->edges.empty()) return {Status::NoRoute, nullptr, nodes};
        mPlan = path;
        return {Status::Ready, std::move(path), nodes};
    }

private:
    bool sameRequest(const Goal& g, const Pathfinder::Budget& b) const {
        return g.type == mGoal->type && g.x == mGoal->x && g.y == mGoal->y && g.z == mGoal->z &&
               g.radius == mGoal->radius && g.cells == mGoal->cells && b.maxNodes == mBudget.maxNodes &&
               b.avoidEdges == mBudget.avoidEdges && b.protectedCells == mBudget.protectedCells && b.shun == mBudget.shun && b.ledges == mBudget.ledges && b.deepBridges == mBudget.deepBridges &&
               b.allowShallowWater == mBudget.allowShallowWater && b.swim == mBudget.swim && b.bridgeTerrain == mBudget.bridgeTerrain &&
               b.digTerrain == mBudget.digTerrain && b.greed == mBudget.greed && b.tools == mBudget.tools;
    }

    // The part of the plan still ahead, without the work that is already done.
    std::shared_ptr<const Path> remaining(const BlockPos& start) const {
        const World& world = World::get();
        for (std::size_t i = mPlan->size(); i-- > 0;) {
            const BlockPos& from = i ? mPlan->edges[i - 1].dest : mPlan->start;
            if (from != start) continue;
            auto path = std::make_shared<Path>();
            path->start = start;
            path->complete = mPlan->complete;
            path->allowShallowWater = mPlan->allowShallowWater;
            path->edges.assign(mPlan->edges.begin() + static_cast<std::ptrdiff_t>(i), mPlan->edges.end());
            for (auto& edge : path->edges) {
                std::erase_if(edge.toBreak, [&](const BlockPos& p) { return bodyCellOpen(world, p, false); });
                std::erase_if(edge.toPlace, [&](const PlaceTask& p) { return world.canWalkOn(p.target); });
                path->cost += edge.cost;
            }
            const auto& first = path->edges.front();
            // The world changed: plan again instead of walking into it.
            if (first.toBreak.empty() && first.toPlace.empty() &&
                !movementClear(world, start, first, path->allowShallowWater)) return nullptr;
            return path;
        }
        return nullptr;
    }

    std::optional<Goal> mGoal;
    Pathfinder::Budget mBudget;
    std::unique_ptr<Pathfinder::Search> mSearch;
    BlockPos mSearchStart{};
    int mSearchTicks = 0;
    bool mEager = false;
    std::shared_ptr<const Path> mPlan;
};

}
