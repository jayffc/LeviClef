#pragma once

#include <memory>
#include <utility>

#include "levibatone/sdk/Types.hpp"
#include "levibatone/sdk/world/Actor.hpp"
#include "Pathfinder.hpp"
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

    // Called from the pre-tick hook. Writes input for this tick.
    using BlockedEdge = std::pair<BlockPos, BlockPos>;
    std::optional<BlockedEdge> tick(sdk::Player *player);

    void setPath(std::shared_ptr<const Path> path);
    void reset(sdk::Player *player = nullptr);
    void pause(sdk::Player* player){clearInput(player);}
    // Moves straight towards a point without a path: swimming, centring, reaching for a drop.
    void steer(sdk::Player *player, const sdk::Vec3 &towards, bool jump, bool sprint = false, bool sneak = false);
    bool hasPath() const { return mPath != nullptr; }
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
    // The next cell of the current path.
    std::optional<sdk::Vec3> heading() const {
        if (!mPath || mEdgeIndex >= mPath->edges.size()) return {};
        return sdk::blockCenter(mPath->edges[mEdgeIndex].dest);
    }

private:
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
    sdk::Vec3 mLastPosition{0, 0, 0};
    AimController mV14WalkAim;
    bool mV14WalkAimFailed=false;
    bool mBreakingNow = false;
    bool mPlacingNow = false;
};

}
