#include "Executor.hpp"

#include <algorithm>
#include <cmath>

#include "../core/GameActions.hpp"
#include "Settings.hpp"
#include "PlayerPosition.hpp"
#include "World.hpp"
#include "MovementClearance.hpp"
#include "Terrain14.hpp"
#include "levibatone/sdk/input/MoveInput.hpp"

namespace levibatone::bot {

namespace {

constexpr double kBlockReach = 4.5; // Baritone blockReachDistance

float wrapDegrees(float degrees) {
    float wrapped = std::fmod(degrees + 180.0f, 360.0f);
    if (wrapped < 0.0f) wrapped += 360.0f;
    return wrapped - 180.0f;
}

// Face of `target` hit by a ray from `eye` — Minecraft face ids:
// 0 down, 1 up, 2 north(-z), 3 south(+z), 4 west(-x), 5 east(+x).
std::uint8_t faceTowards(const sdk::Vec3 &eye, const sdk::Vec3 &center) {
    const float dx = center.x - eye.x;
    const float dy = center.y - eye.y;
    const float dz = center.z - eye.z;
    const float ax = std::abs(dx), ay = std::abs(dy), az = std::abs(dz);
    if (ay >= ax && ay >= az) return dy > 0 ? 0 : 1;
    if (az >= ax) return dz > 0 ? 2 : 3;
    return dx > 0 ? 4 : 5;
}

float distance(const sdk::Vec3 &a, const sdk::Vec3 &b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

BlockPos feetBlock(const sdk::Vec3 &pos) {
    return {static_cast<int>(std::floor(pos.x)), static_cast<int>(std::floor(pos.y)),
            static_cast<int>(std::floor(pos.z))};
}

} // namespace

Executor::Snapshot Executor::snapshot() const {
    Snapshot snap;
    if (mPath) {
        snap.edgeIndex = mEdgeIndex;
        snap.edgeCount = mPath->edges.size();
    }
    snap.breaking = mBreakingNow;
    snap.placing = mPlacingNow;
    snap.stuckTicks = mStuckTicks;
    return snap;
}

void Executor::setPath(std::shared_ptr<const Path> path) {
    mV14WalkAim.resetTarget();mV14WalkAimFailed=false;
    mPath = std::move(path);
    mHold.reset();
    mAim = kNoAim;
    mSlow = mCareful = 0;
    mBreakingNow = mPlacingNow = false;
    mPlaceCooldown = 0;
    mEdgeIndex = 0;
    mAct = Act::Break;
    mActionIndex = 0;
    mEdgeTicks = 0;
    mStuckTicks = 0;
    mJumpHoldTicks = 0;
}

void Executor::reset(sdk::Player *player) {
    if (player && mBreakingNow && mPath && mEdgeIndex < mPath->edges.size()) {
        const auto &blocks = mPath->edges[mEdgeIndex].toBreak;
        if (mActionIndex < blocks.size()) stopBreaking(player, blocks[mActionIndex]);
    }
    if (player) clearInput(player);
    mPath.reset();
    mAct = Act::Break;
    mActionIndex = 0;
    mEdgeIndex = 0;
    mBreakingNow = false;
    mPlacingNow = false;
    mStuckTicks = 0;
}

bool Executor::applyInput(sdk::Player *player, const Input &input) {
    // Start in observation-only mode. Enable only after manual input is verified.
    if (!Settings::get().getBool("v5MoveEnabled", true) && mInputOwner != player) return false;
    auto *move = sdk::getMoveInputComponent(player);
    if (!move) return false;
    mInputOwner = player;
    mJumped |= input.jump;
    mWalked |= input.forward || input.back || input.left || input.right;
    const float sx = Settings::get().getDouble("v4StrafeSign", 1) < 0 ? -1.f : 1.f;
    const float sy = Settings::get().getDouble("v4ForwardSign", 1) < 0 ? -1.f : 1.f;
    const sdk::Vec2 analog{sx * input.analogX, sy * input.analogY};

    const auto set = [](sdk::MoveInputState &state, sdk::MoveInputFlag flag, bool value) {
        sdk::setFlag(state, flag, value);
    };
    for (sdk::MoveInputState *state : {&move->mInputState, &move->mRawInputState}) {
        set(*state, sdk::MoveInputFlag::Up, input.forward);
        set(*state, sdk::MoveInputFlag::Down, input.back);
        set(*state, sdk::MoveInputFlag::Left, input.left);
        set(*state, sdk::MoveInputFlag::Right, input.right);
        set(*state, sdk::MoveInputFlag::JumpDown, input.jump);
        set(*state, sdk::MoveInputFlag::SneakDown, input.sneak);
        set(*state, sdk::MoveInputFlag::SprintDown, input.sprint);
        state->mAnalogMoveVector = analog;
    }
    // Experimental: this field exists in the supplied 1.26.60 SDK layout.
    if (Settings::get().getBool("v4WriteMove", true)) move->mMove = analog;
    return true;
}

void Executor::clearInput(sdk::Player *player) {
    if (!mInputOwner) return;
    if (mInputOwner == player) applyInput(player, Input{});
    mInputOwner = nullptr;
}

bool Executor::lookAt(sdk::Player *player, const sdk::Vec3 &target, float maxStepYaw, float maxStepPitch) {
    if (!player || !core::actions.applyTurnDelta) return false;
    const auto raw = player->position();
    const auto current = player->rotation();
    if (!usablePlayerPosition(raw) || !AimController::finite(current)) return false;
    const auto eye = eyePosition(raw);
    const float dx = target.x - eye.x;
    const float dy = target.y - eye.y;
    const float dz = target.z - eye.z;
    const float horizontal = std::sqrt(dx * dx + dz * dz);
    const float desiredYaw = std::atan2(-dx, dz) * (180.0f / 3.14159265f);
    const float desiredPitch = -std::atan2(dy, horizontal) * (180.0f / 3.14159265f);

    const float deltaYaw = std::clamp(wrapDegrees(desiredYaw - current.y), -maxStepYaw, maxStepYaw);
    const float deltaPitch =
        std::clamp(wrapDegrees(desiredPitch - current.x), -maxStepPitch, maxStepPitch);
    core::actions.applyTurnDelta(player, sdk::Vec2{deltaPitch, deltaYaw});
    return true;
}

bool Executor::lookBlock(sdk::Player *player, const BlockPos &pos) {
    if (!core::actions.applyTurnDelta) return false;
    const sdk::Vec3 center = sdk::blockCenter(pos);
    if (!lookAt(player, center, 45.0f, 40.0f)) return false;
    const auto eye = eyePosition(player->position());
    return distance(eye, center) <= kBlockReach;
}

bool Executor::breakBlock(sdk::Player *player, const BlockPos &pos, bool *instantlyBroke) {
    void *mode = core::actions.mode();
    auto startDestroy = core::actions.startDestroy.load(std::memory_order_acquire);
    if (!mode || !startDestroy) return false;
    if (!lookBlock(player, pos)) return false;
    const auto eye = eyePosition(player->position());
    const std::uint8_t face = faceTowards(eye, sdk::blockCenter(pos));
    bool destroyed = false;
    const bool result = startDestroy(mode, &pos, face, &destroyed);
    if (instantlyBroke) *instantlyBroke = destroyed;
    return result;
}

void Executor::stopBreaking(sdk::Player *player, const BlockPos &pos) {
    void *mode = core::actions.mode();
    auto stopDestroy = core::actions.stopDestroy.load(std::memory_order_acquire);
    if (mode && stopDestroy) stopDestroy(mode, &pos);
}

bool Executor::placeBlock(sdk::Player *player, const PlaceTask &task) {
    void *mode = core::actions.mode();
    auto startBuild = core::actions.startBuild.load(std::memory_order_acquire);
    if (!mode || !startBuild) return false;
    if (!World::get().isSolid(task.click)) return false;
    if (!lookBlock(player, task.click)) return false;
    startBuild(mode, &task.click, task.face, 0);
    return true;
}

// Sprinting carries the player past a waypoint, so the two moves after this one
// must continue on the same line over dry, level ground.
bool Executor::straightAhead(const World &world, const BlockPos &origin) const {
    if (mEdgeIndex + 2 >= mPath->edges.size()) return false;
    BlockPos from = origin;
    const auto& first = mPath->edges[mEdgeIndex].dest;
    const int dx = first.x - origin.x, dz = first.z - origin.z;
    for (std::size_t i = mEdgeIndex; i < mEdgeIndex + 3; ++i) {
        const auto& edge = mPath->edges[i];
        if ((edge.kind != PathEdge::Kind::Walk && edge.kind != PathEdge::Kind::Diagonal) || edge.jump || edge.sneak ||
            edge.enterPortal || !edge.toBreak.empty() || !edge.toPlace.empty() || edge.dest.y != from.y ||
            edge.dest.x - from.x != dx || edge.dest.z - from.z != dz ||
            world.classify(edge.dest) == World::Class::Liquid) return false;
        from = edge.dest;
    }
    return true;
}

void Executor::nextEdge(std::size_t index) {
    mEdgeIndex = index;
    mAct = Act::Break;
    mActionIndex = 0;
    mEdgeTicks = 0;
    mStuckTicks = 0;
}

void Executor::turnTo(sdk::Player *player, const sdk::Vec3 &point, const sdk::Vec2 &rotation) {
    if (!Settings::get().getBool("v14LookWalk", true) || !core::actions.applyTurnDelta || mV14WalkAimFailed) return;
    const auto eye = eyePosition(player->position());
    auto desired = AimController::angles(eye, {point.x, eye.y, point.z});
    desired.x = mGaze;
    const auto turn = mV14WalkAim.tick(rotation, desired);
    if (turn.state == AimController::State::Failed) mV14WalkAimFailed = true;
    else if (turn.state == AimController::State::Aligned) mV14WalkAim.resetTarget(); // The next cell has its own time limit.
    else if (turn.delta.x != 0 || turn.delta.y != 0) core::actions.applyTurnDelta(player, turn.delta);
}

// Runs straight to the farthest cell of the route in reach. False if the next move
// needs care: something to dig or to place, a gap, water, a drop or a tight corner.
bool Executor::stride(sdk::Player *player, const World &world, const sdk::Vec3 &pos, const sdk::Vec2 &rotation, float speed) {
    if (mCareful > 0) { --mCareful; return false; }
    const auto &edges = mPath->edges;
    std::size_t end = mEdgeIndex; // one past the last plain move
    while (end < edges.size() && end < mEdgeIndex + stride::kMoves && stride::plain(cellBefore(end), edges[end])) ++end;
    if (end == mEdgeIndex || !Settings::get().getBool("runStraight", true)) return false;
    const auto level = stride::ground(world, pos);
    if (!level) return false;

    const auto clear = [&](std::size_t i, float half) {
        int ups = std::max(0, cellBefore(mEdgeIndex).y - *level); // No more climbing than on the route itself, or back up to it.
        for (std::size_t k = mEdgeIndex; k <= i; ++k) ups += edges[k].kind == PathEdge::Kind::Ascend;
        return stride::sweep(world, pos, *level, edges[i].dest, ups, half);
    };
    const bool going = mAim >= mEdgeIndex && mAim < end;
    std::size_t aim = going ? mAim : mEdgeIndex;
    auto line = clear(aim, going ? stride::kTight : stride::kBody);
    while (!line && aim > mEdgeIndex) line = clear(--aim, stride::kBody);
    // One look at each cell of a new route, later only at the next ones.
    const std::size_t far = std::min(end, line && going ? aim + 4 : end);
    for (std::size_t i = aim + 1; i < far; ++i)
        if (auto farther = clear(i, stride::kBody)) { line = farther; aim = i; }
    if (!line) return false;
    mAim = aim;

    const auto center = sdk::blockCenter(edges[aim].dest);
    const auto left = [&](const sdk::Vec3 &from) { return std::hypot(center.x - from.x, center.z - from.z); };
    std::size_t next = mEdgeIndex; // Moves the line has left behind count as done.
    while (next < aim && left(sdk::blockCenter(edges[next].dest)) >= left(pos) - .1f) ++next;
    if (next != mEdgeIndex) nextEdge(next);

    const float dx = center.x - pos.x, dz = center.z - pos.z, horizontal = line->length;
    // Whatever comes after it has to begin in the middle of that cell.
    const bool halt = aim + 1 == edges.size() || !stride::plain(edges[aim].dest, edges[aim + 1]);
    const bool grounded = pos.y - *level < .05f;
    // A running jump clears the step without touching it, which would cost all the speed.
    const float takeoff = std::min(line->runUp, speed > .24f ? stride::kRunUp : std::max(.3f, speed * 3.2f));
    if (line->step >= 0 && grounded && line->step <= takeoff) mJumpHoldTicks = 3;

    if (horizontal > .5f) turnTo(player, center, rotation);
    const float yaw = rotation.y * (3.14159265f / 180.f);
    const float scale = horizontal > .0001f ? (halt ? std::min(1.f, horizontal * 2.f) : 1.f) / horizontal : 0.f;
    Input input;
    input.analogX = (dx * std::cos(yaw) + dz * std::sin(yaw)) * scale;
    input.analogY = (-dx * std::sin(yaw) + dz * std::cos(yaw)) * scale;
    input.forward = input.analogY > .1f; input.back = input.analogY < -.1f;
    input.left = input.analogX > .1f; input.right = input.analogX < -.1f;
    if (mJumpHoldTicks > 0) { input.jump = true; --mJumpHoldTicks; }
    input.sprint = !mWalk && input.analogY > .8f && (!halt || horizontal > 2.1f) && Settings::get().getBool("allowSprint");
    // Something the map does not show is in the way.
    if (speed < .03f && horizontal > .5f) { if (++mSlow > 12) { mSlow = 0; mCareful = 60; } }
    else mSlow = 0;
    return applyInput(player, input);
}

bool Executor::executeEdge(sdk::Player *player, const BlockPos& origin, const PathEdge &edge, const sdk::Vec3 &pos, const sdk::Vec2 &rotation) {
    const World &world = World::get();
    if (mPlaceCooldown > 0) --mPlaceCooldown;

    if (mAct == Act::Break) {
        while (mActionIndex < edge.toBreak.size()) {
            const BlockPos& target = edge.toBreak[mActionIndex];
            if (bodyCellOpen(world, target, false)) {
                ++mActionIndex;
                mBreakingNow = false;
                continue;
            }
            const auto eye = eyePosition(player->position());
            if (!terrain14::diggable(world, target) || distance(eye, sdk::blockCenter(target)) > kBlockReach)
                return false;
            mBreakingNow = true;
            bool instant = false;
            breakBlock(player, target, &instant);
            applyInput(player, Input{});
            return true; // Observe the block again before moving or placing.
        }
        mAct = Act::Place;
        mActionIndex = 0;
    }
    if (mAct == Act::Place) {
        while (mActionIndex < edge.toPlace.size()) {
            const PlaceTask& task = edge.toPlace[mActionIndex];
            if (world.canWalkOn(task.target)) {
                ++mActionIndex;
                mPlacingNow = false;
                continue;
            }
            if (world.classify(task.target) != World::Class::Air ||
                !world.canWalkOn(task.click) || terrain14::fluidAdjacent(world, task.target)) return false;
            mPlacingNow = true;
            if (mPlaceCooldown <= 0) {
                placeBlock(player, task);
                mPlaceCooldown = 4;
            }
            Input hold;
            hold.sneak = edge.sneak;
            applyInput(player, hold);
            return true;
        }
        mAct = Act::Move;
        mActionIndex = 0;
    }

    if (!movementClear(world, origin, edge, mPath->allowShallowWater)) return false;
    const auto launch = edge.jump ? jumpLaunch(world, origin, pos, edge.enterPortal) : JumpLaunch::Ready;
    if (launch == JumpLaunch::Blocked) return false;
    const bool centering = launch == JumpLaunch::Center;
    const sdk::Vec3 center = sdk::blockCenter(centering ? origin : edge.dest);
    const float dx = center.x - pos.x;
    const float dz = center.z - pos.z;
    const float horizontal = std::sqrt(dx * dx + dz * dz);
    const float vertical = edge.dest.y - pos.y;

    Input input;
    input.forward = true;
    input.analogY = 1.0f;

    input.sneak = input.sneak || edge.sneak;

    const bool gapJump = !centering && edge.jump && edge.kind == PathEdge::Kind::Walk;
    if (gapJump) {
        const int length = std::max(std::abs(edge.dest.x-origin.x), std::abs(edge.dest.z-origin.z));
        if (mJumpHoldTicks == 0 && feetBlock(pos) == origin && horizontal < length - .15f)
            mJumpHoldTicks = 8;
        if (mJumpHoldTicks > 0) { input.jump = true; --mJumpHoldTicks; }
    }

    switch (centering ? PathEdge::Kind::Walk : edge.kind) {
    case PathEdge::Kind::Ascend:
        if (!edge.jump) break;
        // Jump once close to the base of the step.
        if (horizontal < 1.1f && vertical > 0.1f && mJumpHoldTicks <= 0) {
            mJumpHoldTicks = 6;
        }
        if (mJumpHoldTicks > 0) {
            input.jump = true;
            --mJumpHoldTicks;
        }
        break;
    case PathEdge::Kind::Pillar:
        input.forward = false;
        input.analogY = 0.0f;
        if (mJumpHoldTicks <= 0) mJumpHoldTicks = 5;
        if (mJumpHoldTicks > 0) {
            input.jump = true;
            --mJumpHoldTicks;
        } else {
            mJumpHoldTicks = 5;
        }
        // Place the pillar block under the feet while rising.
        if (vertical > 0.35f && mPlaceCooldown <= 0 && !edge.toPlace.empty()) {
            placeBlock(player, edge.toPlace.front());
            mPlaceCooldown = 3;
        }
        break;
    case PathEdge::Kind::Climb:
        input.jump = edge.dest.y > origin.y;
        break;
    case PathEdge::Kind::Descend:
        // Walk off the edge; gravity handles the rest.
        break;
    case PathEdge::Kind::Walk:
    case PathEdge::Kind::Diagonal:
        break;
    }
    if (edge.water != PathEdge::Water::None) input.jump = world.classify(feetBlock(pos)) == World::Class::Liquid;

    if (horizontal > .15f) turnTo(player, center, rotation);
    // V4: walk in camera-relative coordinates.
    // Minecraft yaw zero faces +Z; positive local X means left (+X at yaw zero).
    if (edge.kind != PathEdge::Kind::Pillar) {
        const float yaw = rotation.y * (3.14159265f / 180.f);
        const float scale = horizontal > 0.0001f ? std::min(1.f, horizontal * 2.f) / horizontal : 0.f;
        const float f = (-dx * std::sin(yaw) + dz * std::cos(yaw)) * scale;
        const float l = ( dx * std::cos(yaw) + dz * std::sin(yaw)) * scale;
        input.analogX = l;
        input.analogY = f;
        input.forward = f > .10f; input.back = f < -.10f;
        input.left = l > .10f; input.right = l < -.10f;
        input.sprint = (gapJump || (!mWalk && !centering && straightAhead(world, origin))) && f > .8f && Settings::get().getBool("allowSprint");
    }
    return applyInput(player, input);
}

void Executor::pause(sdk::Player *player) {
    const auto raw = player ? player->position() : sdk::Vec3{};
    if (player && usablePlayerPosition(raw) && Settings::get().getBool("v5MoveEnabled", true)) {
        const auto feet = feetPosition(raw);
        if (World::get().classify(feetBlock(feet)) == World::Class::Liquid) {
            const auto at = mHold && std::hypot(mHold->x - feet.x, mHold->z - feet.z) < 1.2f && std::abs(mHold->y - feet.y) < 1.f ? *mHold : feet;
            // The current takes most of a step to stand against: with full force after a hand's breadth.
            steer(player, {feet.x + (at.x - feet.x) * 6, at.y, feet.z + (at.z - feet.z) * 6}, false);
            mHold = at;
            return;
        }
    }
    mHold.reset();
    clearInput(player);
}

void Executor::steer(sdk::Player *player, const sdk::Vec3 &towards, bool jump, bool sprint, bool sneak) {
    mHold.reset();
    if (!player || !Settings::get().getBool("v5MoveEnabled", true)) return;
    const auto raw = player->position();
    const auto rotation = player->rotation();
    if (!usablePlayerPosition(raw) || !AimController::finite(rotation)) return clearInput(player);
    const auto feet = feetPosition(raw);
    const float dx = towards.x - feet.x, dz = towards.z - feet.z;
    const float horizontal = std::hypot(dx, dz);
    const float yaw = rotation.y * (3.14159265f / 180.f);
    Input input;
    if (horizontal > .1f) {
        const float scale = std::min(1.f, horizontal * 2.f) / horizontal;
        input.analogX = (dx * std::cos(yaw) + dz * std::sin(yaw)) * scale;
        input.analogY = (-dx * std::sin(yaw) + dz * std::cos(yaw)) * scale;
    }
    input.forward = input.analogY > .1f; input.back = input.analogY < -.1f;
    input.left = input.analogX > .1f; input.right = input.analogX < -.1f;
    input.jump = jump;
    input.sneak = sneak;
    input.sprint = sprint && !sneak && input.analogY > .8f && Settings::get().getBool("allowSprint");
    applyInput(player, input);
}

std::optional<Executor::BlockedEdge> Executor::tick(sdk::Player *player) {
    if (!player) return {};
    if (!mPath || !Settings::get().getBool("v5MoveEnabled", true)) {
        clearInput(player);
        return {};
    }

    const auto raw=player->position();
    const auto rotation=player->rotation();
    if (!usablePlayerPosition(raw) || !AimController::finite(rotation)) {
        clearInput(player);
        return {}; // No movement or stuck budget spent on a bad frame.
    }
    const World &world = World::get();
    const sdk::Vec3 pos = standingPosition(world, feetPosition(raw));

    if (mEdgeIndex >= mPath->edges.size()) {
        reset(player);
        return {};
    }

    const BlockPos feet = feetBlock(pos);

    // Advance over reached destinations.
    while (mEdgeIndex < mPath->edges.size() && reachedMovement(*mPath, mEdgeIndex, feet, pos)) {
        const auto& done = mPath->edges[mEdgeIndex];
        if (!landingOpen(world, done, mPath->allowShallowWater)) break;
        nextEdge(mEdgeIndex + 1);
        mJumpHoldTicks = 0;
    }
    if (mEdgeIndex >= mPath->edges.size()) {
        reset(player);
        return {};
    }

    const PathEdge &edge = mPath->edges[mEdgeIndex];
    const BlockPos origin = cellBefore(mEdgeIndex);
    auto blocked = [&]() -> BlockedEdge {
        BlockedEdge failed{origin, edge.dest};
        reset(player);
        return failed;
    };
    // Return the specific failed edge to the caller before resetting the path.
    const float moved = distance(pos, mLastPosition), speed = std::min(.4f, std::hypot(pos.x - mLastPosition.x, pos.z - mLastPosition.z));
    if (moved < 0.01f) {
        ++mStuckTicks;
    } else {
        mStuckTicks = 0;
    }
    mLastPosition = pos;

    ++mEdgeTicks;
    // Against a current it takes four times as long.
    const bool wading = world.classify(feetBlock(pos)) == World::Class::Liquid;
    const double timeout = edge.cost * (wading ? 12 : 4) + Settings::get().getInt("movementTimeoutTicks", 100);
    if (mEdgeTicks > timeout || mStuckTicks > 60) {
        return blocked();
    }

    if (stride(player, world, pos, rotation, speed)) return {};

    // Off-path recovery: the feet block is neither the previous destination nor
    // the current one — drop the path and let the Bot replan.
    const bool onTrack = feet.x >= std::min(origin.x,edge.dest.x)-1 &&
                         feet.x <= std::max(origin.x,edge.dest.x)+1 &&
                         feet.z >= std::min(origin.z,edge.dest.z)-1 &&
                         feet.z <= std::max(origin.z,edge.dest.z)+1;
    const int sink = edge.water == PathEdge::Water::None ? 1 : 6; // Dropping in goes under for a moment.
    if ((!onTrack || feet.y < std::min(origin.y, edge.dest.y)-sink ||
         feet.y > std::max(origin.y, edge.dest.y)+2) && mEdgeTicks > 5) return blocked();

    if (!executeEdge(player, origin, edge, pos, rotation)) return blocked();
    return {};
}

}
