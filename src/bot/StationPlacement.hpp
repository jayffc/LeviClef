#pragma once
#include "Pathfinder.hpp"
#include "Terrain14.hpp"
#include "Progress21.hpp"
#include <algorithm>
#include <vector>
namespace levibatone::bot::station {
inline bool support(const World& world,const BlockPos& p){
 const auto name=terrain14::name(world,p);
 return world.canWalkOn(p)&&(terrain14::natural(name)||v21::buildingBlock(std::string(name)));
}
inline bool safeTarget(const World& world,const BlockPos& p,const BlockPos& feet){
 return p!=feet&&p!=BlockPos{feet.x,feet.y+1,feet.z}&&world.classify(p)==World::Class::Air&&
  support(world,{p.x,p.y-1,p.z})&&!terrain14::fluidAdjacent(world,p);
}
inline std::vector<BlockPos> nearby(const BlockPos& feet,int radius,int minY,int maxY){
 std::vector<BlockPos> result;
 for(int dy=minY;dy<=maxY;++dy)for(int dx=-radius;dx<=radius;++dx)for(int dz=-radius;dz<=radius;++dz)
  if(dx||dz)result.push_back({feet.x+dx,feet.y+dy,feet.z+dz});
 auto cost=[&](const BlockPos& p){int dx=p.x-feet.x,dy=p.y-feet.y,dz=p.z-feet.z;return dx*dx+dz*dz+3*dy*dy;};
 std::stable_sort(result.begin(),result.end(),[&](auto a,auto b){return cost(a)<cost(b);});
 return result;
}
inline std::vector<PlaceTask> placements(const World& world,const BlockPos& feet,const std::vector<BlockPos>& rejected,int radius=3){
 std::vector<PlaceTask> result;
 for(const auto& p:nearby(feet,radius,-2,1)){
  if(std::find(rejected.begin(),rejected.end(),p)!=rejected.end()||!safeTarget(world,p,feet))continue;
  result.push_back({p,{p.x,p.y-1,p.z},1});
 }
 return result;
}
inline bool canStand(const World& world,const BlockPos& p){
 return world.canWalkThrough(p)&&world.canWalkThrough({p.x,p.y+1,p.z})&&
  support(world,{p.x,p.y-1,p.z})&&!terrain14::hazard(world,p)&&!terrain14::hazard(world,{p.x,p.y+1,p.z});
}
inline bool walkingOnly(const Path& path){
 return path.complete&&!path.edges.empty()&&std::none_of(path.edges.begin(),path.edges.end(),[](const PathEdge& e){return !e.toBreak.empty()||!e.toPlace.empty();});
}
}
