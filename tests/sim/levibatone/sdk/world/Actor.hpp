#pragma once
#include <string>
#include "levibatone/sdk/Types.hpp"
#include "levibatone/sdk/world/Dimension.hpp"

namespace levibatone::sdk {
class Level;
// The simulator owns these objects, so no game memory layout is involved.
class Actor {
public:
    Vec3 location{}, speed{};
    Vec2 facing{};
    Dimension* place = nullptr;
    Level* world = nullptr;
    std::string label;
    Vec3 position() const { return location; }
    Vec3 velocity() const { return speed; }
    Vec2 rotation() const { return facing; }
    Dimension* dimension() const { return place; }
    Level* level() const { return world; }
    std::string& name() { return label; }
};
class Player : public Actor {};
}
