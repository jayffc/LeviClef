#pragma once
#include <optional>
#include <array>
#include <string>
#include <vector>
#include "MovementClearance.hpp"
#include "Terrain14.hpp"
namespace levibatone::bot::netherportal {
enum class Transition { Waiting, Arrived, Unexpected };
inline Transition transition(int departure,int current,int expected){
 if(current<0||current==departure)return Transition::Waiting;
 return departure>=0&&current<=2&&current==expected?Transition::Arrived:Transition::Unexpected;
}
inline bool hasDimensionChanged(int lastKnown,int observed){
 return observed>=0&&lastKnown>=0&&lastKnown!=observed;
}

struct Frame{BlockPos origin{};bool alongX=true;BlockPos at(int x,int y)const{return {origin.x+(alongX?x:0),origin.y+y,origin.z+(alongX?0:x)};}};
inline bool portalBlock(std::string_view name){return name=="portal"||name=="nether_portal";}
inline bool ring(const World& w,const Frame& f){
 for(int x=1;x<=2;++x)if(terrain14::name(w,f.at(x,0))!="obsidian"||terrain14::name(w,f.at(x,4))!="obsidian")return false;
 for(int y=1;y<=3;++y)if(terrain14::name(w,f.at(0,y))!="obsidian"||terrain14::name(w,f.at(3,y))!="obsidian")return false;
 for(int x=1;x<=2;++x)for(int y=1;y<=3;++y){const auto p=f.at(x,y);const auto n=terrain14::name(w,p);
  if(w.classify(p)!=World::Class::Air&&!portalBlock(n)&&n!="fire")return false;
 }
 return true;
}
inline bool active(const World& w,const Frame& f){
 if(!ring(w,f))return false;
 for(int x=1;x<=2;++x)for(int y=1;y<=3;++y)if(!portalBlock(terrain14::name(w,f.at(x,y))))return false;
 return true;
}
struct Entry {BlockPos stand;PathEdge step;};
inline std::vector<Entry> entryOptions(const World& world,const Frame& frame){
 std::vector<Entry> result;
 if(!active(world,frame))return result;
 for(int x=1;x<=2;++x)for(int side:{-1,1})for(int rise:{0,1}){
  const auto opening=frame.at(x,1);
  auto stand=opening;stand.y-=rise;
  if(frame.alongX)stand.z+=side;else stand.x+=side;
  if(!bodyCellOpen(world,stand,false)||!bodyCellOpen(world,{stand.x,stand.y+1,stand.z},false)||
     !terrain14::fullSupport26(world,{stand.x,stand.y-1,stand.z}))continue;
  PathEdge step;step.dest=opening;step.kind=rise?PathEdge::Kind::Ascend:PathEdge::Kind::Walk;
  step.cost=8;step.jump=rise!=0;step.enterPortal=true;
  if(!movementClear(world,stand,step,false))continue;
  if(rise&&!jumpHeadroom(world,{stand.x+.5f,static_cast<float>(stand.y),stand.z+.5f},true))continue;
  result.push_back({stand,std::move(step)});
 }
 return result;
}
inline std::optional<Frame> find(const World& w,const BlockPos& feet){
 for(int y=-2;y<=1;++y)for(int x=-6;x<=6;++x)for(int z=-6;z<=6;++z)for(bool alongX:{true,false}){
  Frame f{{feet.x+x,feet.y+y,feet.z+z},alongX};if(ring(w,f))return f;
 }
 return {};
}
inline std::optional<Frame> findActive(const World& w,const BlockPos& feet){
 std::optional<Frame> best;
 int score=1000;
 for(int y=-2;y<=1;++y)for(int x=-6;x<=6;++x)for(int z=-6;z<=6;++z)for(bool alongX:{true,false}){
  const Frame frame{{feet.x+x,feet.y+y,feet.z+z},alongX};
  const auto opening=frame.at(1,1);
  const int dx=opening.x-feet.x,dy=opening.y-feet.y,dz=opening.z-feet.z;
  const int distance=dx*dx+dy*dy+dz*dz;
  if(distance<score&&portalBlock(terrain14::name(w,opening))&&active(w,frame)){
   best=frame;score=distance;
  }
 }
 return best;
}
struct Cell{BlockPos position;std::string item;};
inline std::array<Cell,14> construction(const Frame& f){
 std::array<Cell,14> result{};int n=0;
 for(int x=0;x<4;++x)result[n++]={f.at(x,0),x==0||x==3?"cobblestone":"obsidian"};
 for(int y=1;y<=3;++y){result[n++]={f.at(0,y),"obsidian"};result[n++]={f.at(3,y),"obsidian"};}
 for(int x=0;x<4;++x)result[n++]={f.at(x,4),x==0||x==3?"cobblestone":"obsidian"};
 return result;
}
inline bool cellReady(const World& w,const Cell& c){
 if(c.item=="obsidian")return terrain14::name(w,c.position)=="obsidian";
 return terrain14::fullSupport26(w,c.position);
}
inline std::vector<BlockPos> protectedCells(const Frame& f){
 std::vector<BlockPos> result;for(int x=0;x<4;++x)for(int y=0;y<5;++y)result.push_back(f.at(x,y));return result;
}
inline bool buildable(const World& w,const Frame& f){
 for(const auto& c:construction(f)){
  if(!cellReady(w,c)&&w.classify(c.position)!=World::Class::Air)return false;
  if(terrain14::fluidAdjacent(w,c.position))return false;
 }
 for(int x=0;x<4;++x){
  if(!terrain14::fullSupport26(w,f.at(x,-1)))return false;
  for(int side:{-1,1})for(int y=0;y<5;++y){
   auto p=f.at(x,y);if(f.alongX)p.z+=side;else p.x+=side;
   if(w.classify(p)!=World::Class::Air&&!terrain14::fullSupport26(w,p))return false;
  }
 }
 for(int x=1;x<=2;++x)for(int y=1;y<=3;++y)if(w.classify(f.at(x,y))!=World::Class::Air)return false;
 return true;
}
inline int missingObsidian(const World& w,const Frame& f){int n=0;for(auto c:construction(f))if(c.item=="obsidian"&&!cellReady(w,c))++n;return n;}
inline std::optional<Frame> site(const World& w,const BlockPos& feet){
 std::optional<Frame> best;int score=100000;
 for(int x=-5;x<=5;++x)for(int z=-5;z<=5;++z)for(bool alongX:{true,false}){
  Frame f{{feet.x+x,feet.y,feet.z+z},alongX};if(!buildable(w,f))continue;
  bool player=false;for(auto c:construction(f))if(c.position==feet||c.position==BlockPos{feet.x,feet.y+1,feet.z})player=true;
  if(player)continue;
  const int cost=missingObsidian(w,f)*100+x*x+z*z;if(cost<score){score=cost;best=f;}
 }
 return best;
}

}
