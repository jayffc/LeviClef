#pragma once
#include <cmath>
#include "Terrain14.hpp"
namespace levibatone::bot {
// The player is wider than its feet block: an adjacent overhang can stop a
// jump even when the center column used by the planner is clear.
inline bool jumpHeadroom(const World& world,const sdk::Vec3& feet,bool enterPortal=false){
 const int y=static_cast<int>(std::floor(feet.y))+2;
 for(int x=static_cast<int>(std::floor(feet.x-.30f));x<=static_cast<int>(std::floor(feet.x+.30f));++x)
  for(int z=static_cast<int>(std::floor(feet.z-.30f));z<=static_cast<int>(std::floor(feet.z+.30f));++z)
   {
    const BlockPos p{x,y,z};
    const auto c=world.classify(p);
    if(c==World::Class::Air||c==World::Class::Passable||c==World::Class::Climbable)continue;
    if(enterPortal){
     const auto id=terrain14::name(world,p);
     if(id=="portal"||id=="nether_portal")continue;
    }
    return false;
   }
 return true;
}
}
