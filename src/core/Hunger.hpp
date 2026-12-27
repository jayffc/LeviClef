#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "levibatone/sdk/world/Actor.hpp"

namespace levibatone::core {

// Load address of libminecraftpe.so when it is the one verified build, else 0.
std::uintptr_t supportedMinecraftBase();
// Food level 0-20, or nothing when it cannot be read.
std::optional<int> hunger(sdk::Player *player);
// Health points, 20 when unhurt, or nothing when they cannot be read.
std::optional<float> health(sdk::Player *player);
// How the health is read, or how far the search for it came.
std::string healthSource();

}
