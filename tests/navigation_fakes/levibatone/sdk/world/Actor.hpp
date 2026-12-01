#pragma once
#include "levibatone/sdk/Types.hpp"

namespace levibatone::sdk {
// The host supplies observed positions. Minecraft physics runs on the device.
class Actor {
public:
    Vec3 location{};
    Vec2 facing{};
    Vec3 position() const { return location; }
    Vec2 rotation() const { return facing; }
};
class Player : public Actor {};
}
