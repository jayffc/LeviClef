#pragma once

#include "levibatone/sdk/world/Actors.hpp"
#include <cmath>
#include <optional>

namespace levibatone::bot {
struct FollowMatch {
    void* actor{};
    sdk::BlockPos feet{};
};

// Only confirmed players can be passed to a Player-specific accessor.
template<class Matches, class Position>
std::optional<FollowMatch> selectFollowTarget(
    const sdk::DistanceSortedActor* begin, const sdk::DistanceSortedActor* end,
    const void* local, sdk::ActorIsPlayerFn isPlayer, Matches matches, Position position) {
    if (!begin || !end || !isPlayer) return {};
    for (auto it = begin; it != end; ++it) {
        void* actor = it->mActor;
        if (!actor || actor == local || !isPlayer(actor) || !matches(actor)) continue;
        const auto p = position(actor);
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) ||
            std::abs(p.x) > 30000001.f || std::abs(p.z) > 30000001.f || std::abs(p.y) > 4096.f)
            continue;
        return FollowMatch{actor,{int(std::floor(p.x)),int(std::floor(p.y)),int(std::floor(p.z))}};
    }
    return {};
}
}
