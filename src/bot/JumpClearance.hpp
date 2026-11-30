#pragma once
#include <cmath>
#include "World.hpp"
namespace levibatone::bot {
// The player is wider than its feet block: an adjacent overhang can stop a
// jump even when the center column used by the planner is clear.
inline bool jumpHeadroom(const World& world,const sdk::Vec3& feet){
 const int y=static_cast<int>(std::floor(feet.y))+2;
 for(int x=static_cast<int>(std::floor(feet.x-.30f));x<=static_cast<int>(std::floor(feet.x+.30f));++x)
  for(int z=static_cast<int>(std::floor(feet.z-.30f));z<=static_cast<int>(std::floor(feet.z+.30f));++z)
   if(!world.canWalkThrough({x,y,z}))return false;
 return true;
}
}
