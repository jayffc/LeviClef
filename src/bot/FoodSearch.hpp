#pragma once
#include <algorithm>
#include <optional>
#include <utility>
#include <vector>
#include "Terrain14.hpp"
#include "ReturnRoute.hpp"
#include "Pathfinder.hpp"
#include "Settings.hpp"
#include <cmath>
#include <limits>
namespace levibatone::bot {
inline bool shallowWater(const auto& world,const BlockPos& p){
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
// A vertical opening alone does not establish that the player escaped a shaft.
inline bool surfaceExit(const World& world,const BlockPos& feet){
 if(!openToSky(world,feet))return false;
 static constexpr BlockPos directions[]={{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}};
 for(auto d:directions){
  for(int rise:{0,1,-1}){
   const BlockPos next{feet.x+d.x,feet.y+rise,feet.z+d.z};
   if(rise>0 && !world.canWalkThrough({feet.x,feet.y+2,feet.z}))continue;
   // On a step down, the player enters the adjacent column before falling.
   if(rise<0 && (Settings::get().getInt("maxFallHeightNoWater",3)<1 ||
      !world.canWalkThrough({next.x,feet.y+1,next.z})))continue;
   if(world.canWalkThrough(next) && world.canWalkThrough({next.x,next.y+1,next.z}) &&
      terrain14::fullSupport26(world,{next.x,next.y-1,next.z}) &&
      !terrain14::hazard(world,next) && openToSky(world,next))return true;
  }
 }
 return false;
}

// A safe crossing may span more than one block. Do not mistake its middle
// for a shaft, but only preserve a surface route that was already verified.
inline bool keepFoodSurface(const World& world,const BlockPos& feet,bool wasOnSurface){
 if(wasOnSurface&&shallowWater(world,feet))return openToSky(world,feet);
 return surfaceExit(world,feet);
}

// Leaves may hide a candidate, but only a clear sight line permits a strike.
inline bool huntSight(const World& world, const sdk::Vec3& eye, const sdk::Vec3& body, bool allowLeaves=false) {
 if (!std::isfinite(eye.x) || !std::isfinite(eye.y) || !std::isfinite(eye.z) ||
     std::abs(eye.x)>30000001.f || std::abs(eye.z)>30000001.f || eye.y< -66.f || eye.y>322.f) return false;
 const double dx=double(body.x)-eye.x, dy=double(body.y)-eye.y, dz=double(body.z)-eye.z;
 const double distance=std::sqrt(dx*dx+dy*dy+dz*dz);
 if (!std::isfinite(distance) || distance>33.0) return false;
 // Traverse cell boundaries exactly. A thin intersection at a corner can fall
 // between two evenly spaced samples. Stop at the body cell, including it.
 const double start[]={eye.x,eye.y,eye.z}, delta[]={dx,dy,dz};
 int cell[]={int(std::floor(eye.x)),int(std::floor(eye.y)),int(std::floor(eye.z))};
 const int end[]={int(std::floor(body.x)),int(std::floor(body.y)),int(std::floor(body.z))};
 int step[3];
 double next[3], stride[3];
 for(int axis=0;axis<3;++axis){
  step[axis]=delta[axis]>0 ? 1 : -1;
  stride[axis]=delta[axis]==0 ? std::numeric_limits<double>::infinity() : 1/std::abs(delta[axis]);
  const double boundary=cell[axis]+(step[axis]>0 ? 1 : 0);
  next[axis]=cell[axis]==end[axis] ? std::numeric_limits<double>::infinity() :
                                     (boundary-start[axis])/delta[axis];
 }
 while(world.canWalkThrough({cell[0],cell[1],cell[2]}) ||
       (allowLeaves && terrain14::leaves(terrain14::name(world,{cell[0],cell[1],cell[2]})))){
  if(cell[0]==end[0] && cell[1]==end[1] && cell[2]==end[2])return true;
  const double crossing=std::min({next[0],next[1],next[2]});
  for(int axis=0;axis<3;++axis){
   if(next[axis]!=crossing)continue;
   cell[axis]+=step[axis];
   next[axis]=cell[axis]==end[axis] ? std::numeric_limits<double>::infinity() : next[axis]+stride[axis];
  }
 }
 return false;
}

// Once inside the near-goal cube, an out-of-reach hunter needs a closer waypoint.
inline int huntApproachRadius(const BlockPos& feet,const BlockPos& animal){
 const Goal near{Goal::Type::Near,animal.x,animal.y,animal.z,1};
 return near.isInGoal(feet)?0:1;
}

inline bool surfaceHuntCandidate(const World& world,const BlockPos& feet,const sdk::Vec3& eye,const sdk::Vec3& position,bool hunterOutside){
 if(!hunterOutside||!std::isfinite(position.x)||!std::isfinite(position.y)||!std::isfinite(position.z)||
    std::abs(position.x)>30000000.f||std::abs(position.z)>30000000.f||position.y< -64.f||position.y>=319.f)return false;
 const BlockPos target{int(std::floor(position.x)),int(std::floor(position.y)),int(std::floor(position.z))};
 return std::abs(target.y-feet.y)<=3 &&
        huntSight(world,eye,{position.x,position.y+.5f,position.z},true) && openToSky(world,target);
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
  if(visited.size()>=64)return {};
  if(std::find(visited.begin(),visited.end(),current)==visited.end())visited.push_back(current);
  if(visited.size()>=64)return {};
  auto offer=[&](int dx,int dz)->std::optional<BlockPos>{
   auto candidate=std::pair{current.first+dx,current.second+dz};
   BlockPos p{candidate.first*16+8,feet.y,candidate.second*16+8};
   if(std::abs(p.x)>29999984||std::abs(p.z)>29999984||
      std::find(visited.begin(),visited.end(),candidate)!=visited.end())return {};
   visited.push_back(candidate);
   return p;
  };
  for(int r=1;r<=4;++r) {
   if(auto p=offer(r,0))return p;
   for(int i=-r;i<=r;++i) {
    if(auto p=offer(i,r))return p;
    if(auto p=offer(i,-r))return p;
   }
   for(int i=1-r;i<r;++i) {
    if(auto p=offer(-r,i))return p;
    if(i!=0)if(auto p=offer(r,i))return p;
   }
  }
  return {};
 }
};
}
