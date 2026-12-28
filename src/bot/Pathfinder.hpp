#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>
#include <utility>

#include "levibatone/sdk/Types.hpp"

namespace levibatone::bot {

using sdk::BlockPos;
using sdk::Vec2;
using sdk::Vec3;

// Best tool of each kind in the inventory: 0 none, 1 wood ... 5 netherite.
struct DigTools {
    int pickaxe = 2, shovel = 0, axe = 0, hoe = 0; // assumed while the inventory is unknown
    bool operator==(const DigTools&) const = default;
};

// Goal types matching Baritone's GoalBlock / GoalXZ / GoalNear.
struct Goal {
    enum class Type { Block, XZ, Near, NearXZ, Land /* the nearest cell that is not deep water */, Any /* of `cells` */,
                      Away /* at least `radius` from there, whatever the height */,
                      AnyNear /* within `radius` of one of `cells` */ };

    Type type = Type::Block;
    int x = 0;
    int y = 0;
    int z = 0;
    int radius = 0;
    std::vector<BlockPos> cells; // Any: all of them within `radius` of x, y, z

    static Goal any(const BlockPos &around, std::vector<BlockPos> cells);
    // Whichever of these is reached first; and which one that is from some place.
    static Goal anyNear(std::vector<BlockPos> cells);
    BlockPos closest(const BlockPos &pos) const;
    bool isInGoal(const BlockPos &pos) const;
    double heuristic(const BlockPos &pos) const;
};

// A block to place while executing the edge: target = where the new block
// should end up; click = the existing block to click and on which face.
struct PlaceTask {
    BlockPos target{};
    BlockPos click{};
    std::uint8_t face = 1; // 0 down, 1 up, 2 north, 3 south, 4 west, 5 east
};

// A single movement from one block to the next, with the blocks that must be
// broken or placed first — the C++ analogue of Baritone's Movement classes.
struct PathEdge {
    enum class Kind { Walk, Diagonal, Ascend, Descend, Pillar, Climb };
    enum class Water : std::uint8_t { None, Swim, Leave }; // Swim: ends afloat; Leave: from there onto land

    BlockPos dest{};
    Kind kind = Kind::Walk;
    double cost = 0.0;
    std::vector<BlockPos> toBreak;
    std::vector<PlaceTask> toPlace;
    bool jump = false;
    bool sneak = false;
    bool enterPortal = false; // final step into a portal already observed by the portal task
    Water water = Water::None;
};

struct Path {
    std::vector<PathEdge> edges;
    BlockPos start{};
    bool complete = false; // reached the goal (false = partial, budget exhausted)
    double cost = 0.0;

    bool allowShallowWater = false;

    std::size_t size() const { return edges.size(); }
    std::shared_ptr<const Path> prefix(std::size_t length) const;
};

// Baritone's A* over movements, with a node/time budget and best-so-far
// fallback so long-distance goals still produce a usable partial path.
class Pathfinder {
public:
    // Whether routes may cross deep water, and whether they may end in it.
    enum class Swim : std::uint8_t { Never, Cross, Float };
    // Every step within `radius` costs `wall` on top, and up to 40 more in the middle.
    struct Shun {
        BlockPos at;
        int radius = 0, wall = 0; // radius 0: wherever things lying there would be picked up
        bool operator==(const Shun&) const = default;
    };
    struct Budget {
        std::optional<BlockPos> avoidFirst;
        std::vector<std::pair<BlockPos,BlockPos>> avoidEdges;
        std::vector<BlockPos> protectedCells;
        std::vector<Shun> shun; // places to keep away from where possible
        double ledges = 0; // extra cost of a step beside a long way down
        std::function<bool(const BlockPos&)> keep; // blocks no route may dig; the same as long as the goal is
        bool allowShallowWater = false;
        Swim swim = Swim::Never;
        bool bridgeTerrain = false;
        bool deepBridges = false; // also where a fall would hurt
        int blocks = 64; // how many a route may place
        bool digTerrain = false; // opt-in per search, never for pickup
        DigTools tools;          // decide how long digging takes
        double greed = 1.0; // above 1, head for the goal sooner and accept a slightly longer route
        int maxNodes = 15000;
        int timeoutMs = 300;
        int failureTimeoutMs = 1500;
    };

    // Call synchronously on the game thread while the current BlockSource is valid.
    static std::shared_ptr<const Path> calculate(const BlockPos &start, const Goal &goal, const Budget &budget);

    // The same search, resumable over several game ticks so that a wide detour
    // does not have to fit inside one frame. Game thread only.
    class Search {
    public:
        Search(const BlockPos &start, const Goal &goal, const Budget &budget);
        ~Search();
        bool loaded() const;
        // Continues until `nodeLimit` total expansions or the time slice ends.
        // Returns true once the search is over (goal, dead end or maxNodes).
        bool run(int nodeLimit, int milliseconds);
        int nodesConsidered() const;
        bool foundStep() const;
        double blocksGained() const; // how much closer the best endpoint is
        std::shared_ptr<const Path> result() const;

    private:
        friend class Pathfinder;
        struct State;
        std::unique_ptr<State> mState;
    };

    // Filled in by the last calculate() or Search::result() call for HUD display.
    struct Stats {
        int nodesConsidered = 0;
        bool partial = false;
    };
    static Stats lastStats();
};

}
