#pragma once
#include "Pathfinder.hpp"
#include "Terrain14.hpp"
#include "Progress21.hpp"
#include "Ray18.hpp"
#include "AimController.hpp"
#include <algorithm>
#include <memory>
#include <vector>
namespace levibatone::bot::station {
inline bool support(const World& world,const BlockPos& p){
 const auto name=terrain14::name(world,p);
 return terrain14::fullSupport26(world,p)||(world.canWalkOn(p)&&v21::buildingBlock(std::string(name)));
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
// Whether the player can still leave, on foot or by digging, once a workstation stands at p:
// routes never break one, so four of them around the player are a cell.
inline bool leavesWay(const World& world,const BlockPos& feet,const BlockPos& p){
 const auto open=[&](const BlockPos& c){return c!=p&&(world.canWalkThrough(c)||terrain14::natural(terrain14::name(world,c)));};
 for(const BlockPos d:{BlockPos{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}})
  if(open({feet.x+d.x,feet.y,feet.z+d.z})&&open({feet.x+d.x,feet.y+1,feet.z+d.z}))return true;
 return false;
}
inline std::vector<PlaceTask> placements(const World& world,const BlockPos& feet,const std::vector<BlockPos>& rejected,int radius=3){
 std::vector<PlaceTask> result;
 for(const auto& p:nearby(feet,radius,-2,1)){
  if(std::find(rejected.begin(),rejected.end(),p)!=rejected.end()||!safeTarget(world,p,feet)||!leavesWay(world,feet,p))continue;
  result.push_back({p,{p.x,p.y-1,p.z},1});
 }
 return result;
}
// Clear only disposable cover above an existing safe floor, never excavate a
// workstation pit or replace an occupied player cell.
inline std::vector<BlockPos> clearableTargets(const World& world,const BlockPos& feet,const std::vector<BlockPos>& rejected){
 std::vector<BlockPos> result;
 for(auto p:nearby(feet,3,-2,1)){
  if(p==feet||p==BlockPos{feet.x,feet.y+1,feet.z}||std::find(rejected.begin(),rejected.end(),p)!=rejected.end())continue;
  if(terrain14::disposable(terrain14::name(world,p))&&terrain14::diggable(world,p)&&support(world,{p.x,p.y-1,p.z})&&!terrain14::fluidAdjacent(world,p))result.push_back(p);
 }
 return result;
}
// Sealed in by rock, with nowhere else to go: blocks that leave a place for a
// workstation when dug out. Nothing that may be somebody's wall.
inline std::vector<BlockPos> niches(const World& world,const BlockPos& feet,const std::vector<BlockPos>& rejected){
 std::vector<BlockPos> result;
 for(const int dy:{1,0})for(const BlockPos d:{BlockPos{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}}){
  const BlockPos p{feet.x+d.x,feet.y+dy,feet.z+d.z};
  const auto name=terrain14::name(world,p);
  if(std::find(rejected.begin(),rejected.end(),p)==rejected.end()&&terrain14::natural(name)&&!terrain14::building(name)&&
     terrain14::diggable(world,p)&&!terrain14::looseAbove(world,p)&&support(world,{p.x,p.y-1,p.z})&&leavesWay(world,feet,p))result.push_back(p);
 }
 return result;
}
inline bool visible(const World& world,const sdk::Vec3& eye,const PlaceTask& q){
 if(!support(world,q.click))return false;
 auto c=sdk::blockCenter(q.click);
 sdk::Vec3 point{c.x+.46f*(q.target.x-q.click.x),c.y+.46f*(q.target.y-q.click.y),c.z+.46f*(q.target.z-q.click.z)};
 const BlockPos start{int(std::floor(eye.x)),int(std::floor(eye.y)),int(std::floor(eye.z))};
 auto hit=v18::ray(eye,AimController::angles(eye,point),[&](const BlockPos& p){auto k=world.classify(p);return k==World::Class::Air||(p==start&&k==World::Class::Passable);});
 return hit.valid&&hit.pos==q.click&&hit.face==q.face;
}
inline bool canStand(const World& world,const BlockPos& p){
 return world.canWalkThrough(p)&&world.canWalkThrough({p.x,p.y+1,p.z})&&
  support(world,{p.x,p.y-1,p.z})&&!terrain14::hazard(world,p)&&!terrain14::hazard(world,{p.x,p.y+1,p.z});
}
// Could a workstation be put down from here?
inline bool usefulStand(const World& world,const BlockPos& stand){
 if(!canStand(world,stand))return false;
 const sdk::Vec3 eye{stand.x+.5f,stand.y+1.62f,stand.z+.5f};
 const auto choices=placements(world,stand,{},2);
 return std::any_of(choices.begin(),choices.end(),[&](const PlaceTask& task){return visible(world,eye,task);})||
  !clearableTargets(world,stand,{}).empty();
}
// One search for the nearest of all `stands`. It may go on for several ticks:
// a time limit would make a slow device miss a way that a fast one finds.
inline std::unique_ptr<Pathfinder::Search> approachSearch(const BlockPos& start,std::vector<BlockPos> stands,bool dig,bool place,const DigTools& tools={}){
 Pathfinder::Budget budget;budget.maxNodes=4096;budget.allowShallowWater=true;
 budget.digTerrain=dig;budget.bridgeTerrain=place;budget.tools=tools;
 return std::make_unique<Pathfinder::Search>(start,Goal::any(start,std::move(stands)),budget);
}
inline std::shared_ptr<const Path> approachPath(const Pathfinder::Search& search){
 auto path=search.result();
 return path&&path->complete&&!path->edges.empty()&&path->edges.size()<=32?path:nullptr;
}
inline bool walkingOnly(const Path& path){
 return path.complete&&!path.edges.empty()&&std::none_of(path.edges.begin(),path.edges.end(),[](const PathEdge& e){return !e.toBreak.empty()||!e.toPlace.empty();});
}
}
