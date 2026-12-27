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
// The one of them that leads there.
inline int headingTo(const BlockPos& from,const BlockPos& to){
 return int(std::lround(std::atan2(double(from.x-to.x),double(to.z-from.z))/(3.14159265358979/4)))&7;
}
// How far the Nether is loaded around a place, in blocks: the lowest layer is bedrock everywhere.
inline int netherLoaded(const World& world,const BlockPos& at,int most=160){
 for(int far=16;far<=most;far+=16)for(const int h:{0,2,4,6})
  if(terrain14::name(world,{at.x+kHeadings[h][0]*far,0,at.z+kHeadings[h][1]*far})!="bedrock")return far-16;
 return most;
}
// How far out the square with the n-th place is, for someone who sees `view` blocks around.
inline int ringAway(int n,int view){return view+16+n/8*(2*view-32);}
// The n-th place to pass on widening squares around where a search began: as
// much ground as straight on, and never far from the way back.
inline BlockPos ringPlace(const BlockPos& center,int first,int n,int view=80){
 const int away=ringAway(n,view),h=(first+n)&7;
 return {center.x+kHeadings[h][0]*away,center.y,center.z+kHeadings[h][1]*away};
}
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
// From underground: the place under the open sky that is the least trouble to get to.
inline std::optional<BlockPos> wayUp(const World& world,const BlockPos& here,const std::vector<BlockPos>& visited){
 std::optional<BlockPos> best;double least=1e9;
 for(const int away:{0,7,14,21,28})for(int h=0;h<(away?8:1);++h){
  const int reach=away*(h%2?5:7)/7,x=here.x+kHeadings[h][0]*reach,z=here.z+kHeadings[h][1]*reach;
  const auto ground=openGround(world,x,z);
  if(!ground||!world.canWalkOn(*ground)||terrain14::hazard(world,*ground))continue;
  const BlockPos p{x,ground->y+1,z};
  if(std::any_of(visited.begin(),visited.end(),[&](const BlockPos& old){return std::hypot(double(old.x-p.x),double(old.z-p.z))<6;}))continue;
  const double cost=std::max(0,p.y-here.y)*1.5+away;
  if(cost<least){least=cost;best=p;}
 }
 return best;
}
// The floor of a cavern in that column closest to `y`, or nothing where there is none to stand on.
inline std::optional<BlockPos> cavernFloor(const World& world,int x,int y,int z){
 for(int d=0;d<=48;++d)for(const int at:{y+d,y-d}){
  if(at<33||at>110||(d==0&&at!=y))continue;
  const BlockPos p{x,at-1,z};
  if(!world.canWalkOn(p)||terrain14::hazard(world,p))continue;
  bool room=true;
  for(int h=0;h<4&&room;++h)room=world.canWalkThrough({x,at+h,z})&&!terrain14::hazard(world,{x,at+h,z});
  if(room)return p;
 }
 return {};
}
// Straight on as long as that leads over dry land to somewhere new, otherwise the smallest turn that does.
inline SearchStep nextSearchStep(const World& world,const BlockPos& feet,int heading,const std::vector<BlockPos>& visited,bool surface,
                                 const std::vector<Pathfinder::Shun>& shun={}){
 SearchStep best;double bestScore=-1e9;
 for(const int turn:{0,1,-1,2,-2,3,-3,4}){
  const int h=(heading+turn)&7,reach=(surface?48:32)*(h%2?5:7)/7; // a diagonal counts double
  const BlockPos p{feet.x+kHeadings[h][0]*reach,feet.y,feet.z+kHeadings[h][1]*reach};
  if(std::abs(p.x)>29999000||std::abs(p.z)>29999000)continue;
  double room=48;int again=-1;
  for(const auto& old:visited){const double d=std::hypot(double(old.x-p.x),double(old.z-p.z));room=std::min(room,d);again+=d<8;}
  double score=std::min(room,28.)*4-std::abs(turn)*2-std::max(0,again)*12; // Not the same failure over and over.
  for(const auto& [at,radius,wall]:shun)score-=std::max(0.,radius+8-std::hypot(double(at.x-p.x),double(at.z-p.z)))*4;
  Goal goal{Goal::Type::NearXZ,p.x,p.y,p.z,4,{}};
  if(surface)if(const auto ground=openGround(world,p.x,p.z)){
   goal={Goal::Type::Near,p.x,ground->y+1,p.z,4,{}};
   const auto name=terrain14::name(world,*ground);
   score+=terrain14::hazard(world,*ground)?-40:name=="grass_block"?12:6;
  }
  if(!surface){ // Below a roof: from one cavern floor to the next, not through the rock.
   if(const auto ground=cavernFloor(world,p.x,feet.y,p.z)){goal={Goal::Type::Near,p.x,ground->y+1,p.z,4,{}};score+=6;}
   else score-=40;
  }
  if(score>bestScore){bestScore=score;best={goal,h};}
 }
 return best;
}
}
