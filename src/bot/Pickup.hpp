#pragma once
#include <cmath>
#include <optional>
#include <string_view>
#include "levibatone/sdk/Types.hpp"

namespace levibatone::bot {

// One dropped item on its way into the inventory.
struct Pickup {
    static constexpr int kWait = 20;    // a fresh drop cannot be taken for half a second
    static constexpr int kLimit = 400;  // ticks for one drop, walking and digging included
    static constexpr double kMaxRoute = 500; // ticks of travel a drop is worth

    sdk::BlockPos cell{};               // where it lies, seen or estimated
    std::optional<sdk::Vec3> seen;
    int ticks = 0, waited = 0, polls = 0;
    bool exact = false;                 // waiting beside it was not enough

    // The game collects items that touch the player's box grown by one block
    // sideways and half a block up and down.
    static bool within(const sdk::Vec3& feet, const sdk::Vec3& item) {
        const float up = item.y - feet.y;
        return std::abs(item.x - feet.x) < 1.35f && std::abs(item.z - feet.z) < 1.35f && up > -.6f && up < 2.2f;
    }
    // Only looks at the inventory now and then.
    bool inventoryDue() { return ++polls % 5 == 0; }
    bool lookDue() const { return polls % 5 == 3; }
};

// The least a block gives with the right tool, so that a vein is not left early.
inline int leastYield(std::string_view drop) {
    if (drop == "redstone" || drop == "lapis_lazuli") return 4;
    return drop == "raw_copper" ? 2 : 1;
}

}
