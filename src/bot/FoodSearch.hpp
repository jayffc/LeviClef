#pragma once
#include <algorithm>
#include <optional>
#include <utility>
#include <vector>
#include "Terrain14.hpp"
#include "World.hpp"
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
inline bool openToSky(const World& world,const BlockPos& feet){
 if(feet.y < -64||feet.y>=319)return false;
 for(int y=feet.y+2;y<320;++y){
  BlockPos p{feet.x,y,feet.z};const auto c=world.classify(p);
  if(c==World::Class::Air||c==World::Class::Passable||terrain14::leaves(terrain14::name(world,p)))continue;
  return false;
 }
 return true;
}

// Only a clear sight line permits a strike.
inline bool huntSight(const World& world, const sdk::Vec3& eye, const sdk::Vec3& body) {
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
 while(world.canWalkThrough({cell[0],cell[1],cell[2]})){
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

// Where a search on foot goes next, about 50 blocks on.
struct SearchStep {Goal goal;int heading=0;};
// Counted like the player's yaw, in steps of 45 degrees: 0 is south, 2 is west.
inline constexpr int kHeadings[8][2]={{0,1},{-1,1},{-1,0},{-1,-1},{0,-1},{1,-1},{1,0},{1,1}};
// The block that carries whoever walks in the open there, or nothing where that is unknown.
inline std::optional<BlockPos> openGround(const World& world,int x,int z){
 for(int y=319;y>=-64;--y){
  const BlockPos p{x,y,z};const auto c=world.classify(p);
  if(c==World::Class::Air||c==World::Class::Passable||terrain14::leaves(terrain14::name(world,p)))continue;
  if(c==World::Class::Unknown)return {};
  return p;
 }
 return {};
}
// Straight on as long as that leads over dry land to somewhere new, otherwise the smallest turn that does.
inline SearchStep nextSearchStep(const World& world,const BlockPos& feet,int heading,const std::vector<BlockPos>& visited,bool surface){
 SearchStep best;double bestScore=-1e9;
 for(const int turn:{0,1,-1,2,-2,3,-3,4}){
  const int h=(heading+turn)&7,reach=(surface?48:32)*(h%2?5:7)/7; // a diagonal counts double
  const BlockPos p{feet.x+kHeadings[h][0]*reach,feet.y,feet.z+kHeadings[h][1]*reach};
  if(std::abs(p.x)>29999000||std::abs(p.z)>29999000)continue;
  double room=48;
  for(const auto& old:visited)room=std::min(room,std::hypot(double(old.x-p.x),double(old.z-p.z)));
  double score=std::min(room,28.)*4-std::abs(turn)*2;
  Goal goal{Goal::Type::NearXZ,p.x,p.y,p.z,4,{}};
  if(surface)if(const auto ground=openGround(world,p.x,p.z)){
   goal={Goal::Type::Near,p.x,ground->y+1,p.z,4,{}};
   const auto name=terrain14::name(world,*ground);
   score+=terrain14::hazard(world,*ground)?-40:name=="grass_block"?12:6;
  }
  if(score>bestScore){bestScore=score;best={goal,h};}
 }
 return best;
}
}
