#pragma once
#include <algorithm>
#include <optional>
#include <utility>
#include <vector>
#include "Terrain14.hpp"
#include "ReturnRoute.hpp"
#include <cmath>
namespace levibatone::bot {
inline bool shallowWater(const World& world,const BlockPos& p){
 if(terrain14::name(world,p)!="water"||!terrain14::fullSupport26(world,{p.x,p.y-1,p.z}))return false;
 auto head=world.classify({p.x,p.y+1,p.z});
 if(head!=World::Class::Air&&head!=World::Class::Passable)return false;
 static constexpr BlockPos directions[]={{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}};
 for(auto d:directions){
  const auto c=world.classify({p.x+d.x,p.y,p.z+d.z});
  if(c==World::Class::Dangerous||c==World::Class::Unknown)return false;
 }
 return true;
}
// Surface hunting admits only currently visible surface animals. Native actor
// queries can see through stone; proximity is not proof of a reachable target.
inline bool surfaceHuntCandidate(const World& world,const BlockPos& feet,const sdk::Vec3& eye,const sdk::Vec3& position,bool hunterOutside){
 if(!std::isfinite(position.x)||!std::isfinite(position.y)||!std::isfinite(position.z)||
    std::abs(position.x)>30000000.f||std::abs(position.z)>30000000.f||position.y< -64.f||position.y>=319.f)return false;
 const BlockPos target{int(std::floor(position.x)),int(std::floor(position.y)),int(std::floor(position.z))};
 if(std::abs(target.y-feet.y)>3||!hunterOutside||!openToSky(world,target))return false;
 const float dx=position.x-eye.x,dy=position.y+.5f-eye.y,dz=position.z-eye.z;
 const float distance=std::sqrt(dx*dx+dy*dy+dz*dz);
 if(!std::isfinite(distance)||distance>33.f)return false;
 const int steps=std::max(1,int(std::ceil(distance/.2f)));
 for(int i=1;i<steps;++i){
  const float t=float(i)/steps;
  BlockPos p{int(std::floor(eye.x+dx*t)),int(std::floor(eye.y+dy*t)),int(std::floor(eye.z+dz*t))};
  if(!world.canWalkThrough(p))return false;
 }
 return true;
}
inline bool surfaceHuntCandidate(const World& world,const BlockPos& feet,const sdk::Vec3& eye,const sdk::Vec3& position){
 return surfaceHuntCandidate(world,feet,eye,position,openToSky(world,feet));
}
class FoodRegions {
 std::vector<std::pair<int,int>> visited;
 static int chunk(int n){return n>=0?n/16:(n+1)/16-1;}
public:
 void clear(){visited.clear();}
 std::optional<BlockPos> next(const BlockPos& feet){
  const auto current=std::pair{chunk(feet.x),chunk(feet.z)};
  if(std::find(visited.begin(),visited.end(),current)==visited.end())visited.push_back(current);
  if(visited.size()>=64)return {};
  static constexpr std::pair<int,int> directions[]={{1,0},{0,1},{-1,0},{0,-1},{1,1},{-1,1},{-1,-1},{1,-1}};
  for(int radius=1;radius<=4;++radius)for(auto d:directions){
   auto candidate=std::pair{current.first+d.first*radius,current.second+d.second*radius};
   if(std::find(visited.begin(),visited.end(),candidate)!=visited.end())continue;
   BlockPos target{candidate.first*16+8,feet.y,candidate.second*16+8};
   if(std::abs(target.x)>29999984||std::abs(target.z)>29999984)continue;
   visited.push_back(candidate);return target;
  }
  return {};
 }
};
}
