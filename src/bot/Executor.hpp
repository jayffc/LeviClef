#pragma once

#include <memory>
#include <utility>

#include "levibatone/sdk/Types.hpp"
#include "levibatone/sdk/world/Actor.hpp"
#include "Pathfinder.hpp"
#include "Stride.hpp"
#include "World.hpp"
#include "AimController.hpp"

namespace levibatone::bot {

using sdk::BlockPos;
using sdk::Vec3;

// Follows a Path on the game thread, one tick at a time: injects movement
// input, turns the player, and performs the breaks and places each edge
// requires. The analogue of Baritone's PathExecutor.
class Executor {
public:
    struct Snapshot {
        std::size_t edgeIndex = 0;
        std::size_t edgeCount = 0;
        bool breaking = false;
        bool placing = false;
        int stuckTicks = 0;
    };

    // Running costs a point of hunger every 40 blocks, walking next to nothing.
    void walk(bool on) { mWalk = on; }

    // Called from the pre-tick hook. Writes input for this tick.
    using BlockedEdge = std::pair<BlockPos, BlockPos>;
    std::optional<BlockedEdge> tick(sdk::Player *player);

    void setPath(std::shared_ptr<const Path> path);
    // The same route leading farther, or turning off somewhere ahead of the player.
    void extend(std::shared_ptr<const Path> path) { if (mPath && path && mEdgeIndex < path->edges.size()) { mPath = std::move(path); mAim = std::min(mAim, mPath->edges.size() - 1); } }
    void reset(sdk::Player *player = nullptr);
    // Stands still, also where water runs: there it takes steps against the current.
    void pause(sdk::Player* player);
    // Moves straight towards a point without a path: swimming, centring, reaching for a drop.
    void steer(sdk::Player *player, const sdk::Vec3 &towards, bool jump, bool sprint = false, bool sneak = false);
    bool hasPath() const { return mPath != nullptr; }
    // The cells it goes through next.
    std::vector<BlockPos> ahead(std::size_t count) const {
        std::vector<BlockPos> cells;
        for (std::size_t i = mEdgeIndex; mPath && i < mPath->edges.size() && cells.size() < count; ++i) cells.push_back(mPath->edges[i].dest);
        return cells;
    }
    // How far down it looks on the way, in degrees: endermen mind being looked in the face.
    void look(float down) { mGaze = down; }
    // Whether it has pressed jump since the last time somebody asked.
    bool takeJump() { return std::exchange(mJumped, false); }
    // The same for walking.
    bool takeWalk() { return std::exchange(mWalked, false); }
    Snapshot snapshot() const;
    // In, into or out of deep water as part of the route.
    bool swimming() const {
        const auto wet = [&](std::size_t i) { return i < mPath->edges.size() && mPath->edges[i].water != PathEdge::Water::None; };
        return mPath && (wet(mEdgeIndex) || (mEdgeIndex && wet(mEdgeIndex - 1)));
    }
    // Whether one of the next moves comes that close to a place.
    bool passes(const BlockPos& place, float radius, std::size_t moves) const {
        for (std::size_t i = mEdgeIndex + 1; mPath && i < mPath->edges.size() && i < mEdgeIndex + moves; ++i) {
            const auto& c = mPath->edges[i].dest;
            if (std::hypot(float(c.x - place.x), float(c.z - place.z)) < radius && std::abs(c.y - place.y) <= 4) return true;
        }
        return false;
    }
    // The cell of the current path it is moving towards.
    std::optional<sdk::Vec3> heading() const {
        if (!mPath || mEdgeIndex >= mPath->edges.size()) return {};
        return sdk::blockCenter(mPath->edges[mAim > mEdgeIndex && mAim < mPath->edges.size() ? mAim : mEdgeIndex].dest);
    }

private:
    bool mWalk = false;
    float mGaze = 0;
    enum class Act { Move, Break, Place };

    struct Input {
        bool forward = false;
        bool back = false;
        bool left = false;
        bool right = false;
        bool jump = false;
        bool sneak = false;
        bool sprint = false;
        float analogX = 0.0f;
        float analogY = 0.0f;
    };

    bool applyInput(sdk::Player *player, const Input &input);
    void clearInput(sdk::Player *player);
    bool lookAt(sdk::Player *player, const sdk::Vec3 &target, float maxStepYaw = 35.0f, float maxStepPitch = 30.0f);

public:
    // Turns the player toward a block and reports whether it is within reach.
    bool lookBlock(sdk::Player *player, const BlockPos &pos);

private:
    bool breakBlock(sdk::Player *player, const BlockPos &pos, bool *instantlyBroke);
    void stopBreaking(sdk::Player *player, const BlockPos &pos);
    bool placeBlock(sdk::Player *player, const PlaceTask &task);

    bool straightAhead(const World &world, const BlockPos &origin) const;
    BlockPos cellBefore(std::size_t edge) const { return edge ? mPath->edges[edge - 1].dest : mPath->start; }
    bool stride(sdk::Player *player, const World &world, const sdk::Vec3 &pos, const sdk::Vec2 &rotation, float speed);
    void turnTo(sdk::Player *player, const sdk::Vec3 &point, const sdk::Vec2 &rotation);
    void nextEdge(std::size_t index);
    bool executeEdge(sdk::Player *player, const BlockPos& origin, const PathEdge &edge, const sdk::Vec3 &pos, const sdk::Vec2 &rotation);

    sdk::Player *mInputOwner = nullptr; // identity only; never dereferenced
    bool mJumped = false, mWalked = false;
    std::shared_ptr<const Path> mPath;
    std::size_t mEdgeIndex = 0;
    Act mAct = Act::Break;
    std::size_t mActionIndex = 0;
    int mJumpHoldTicks = 0;
    int mPlaceCooldown = 0;
    int mEdgeTicks = 0;
    int mStuckTicks = 0;
    std::optional<sdk::Vec3> mHold; // where it stands in the water
    sdk::Vec3 mLastPosition{0, 0, 0};
    AimController mV14WalkAim;
    bool mV14WalkAimFailed=false;
    static constexpr std::size_t kNoAim = static_cast<std::size_t>(-1);
    std::size_t mAim = kNoAim; // the edge whose cell it runs to in a straight line
    int mSlow = 0, mCareful = 0; // ticks without headway on such a line, and left to go cell by cell after it
    bool mBreakingNow = false;
    bool mPlacingNow = false;
};

}
