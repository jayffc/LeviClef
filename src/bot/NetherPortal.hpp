#pragma once
#include <algorithm>
#include <array>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>
#include "MovementClearance.hpp"
#include "SurvivalTasks.hpp"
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
// Right in front of the opening on either side, level with it or one lower, whether
// anybody could stand there now or not.
inline std::vector<BlockPos> thresholds(const Frame& frame){
 std::vector<BlockPos> result;
 for(int rise:{0,1})for(int x=1;x<=2;++x)for(int side:{-1,1}){
  auto p=frame.at(x,1-rise);(frame.alongX?p.z:p.x)+=side;result.push_back(p);
 }
 return result;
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
// What it takes to have a portal at a place: how much work, and the cells that
// have to be free, inside and on the side to walk in from.
struct Works{int cost=0;std::vector<BlockPos> room;};
// Nothing where liquids, loose blocks or anything somebody may have built are in
// the way, or where it costs `most` or more.
inline std::optional<Works> works(const World& w,const Frame& f,int most=1000){
 Works result;
 // What digging it out costs, or 0 where nobody should.
 const auto dig=[&](const BlockPos& p){
  const auto name=terrain14::name(w,p);
  if(terrain14::falling(terrain14::name(w,{p.x,p.y+1,p.z})))return 0;
  if(terrain14::building(name)||v12::woodLog(name))return 8;
  return terrain14::natural(name)||name.ends_with("_ore")?1:0;
 };
 for(int x=0;x<4;++x)if(!terrain14::fullSupport26(w,f.at(x,-1)))return {};
 for(const auto& c:construction(f)){
  if(cellReady(w,c))continue;
  if(terrain14::hazard(w,c.position)||terrain14::fluidAdjacent(w,c.position))return {};
  result.cost+=2;
  if(w.classify(c.position)==World::Class::Air)continue;
  const int cost=dig(c.position);
  if(!cost||(result.cost+=cost)>=most)return {};
 }
 const auto open=[&](const BlockPos& p,int& cost){
  if(terrain14::hazard(w,p)||terrain14::fluidAdjacent(w,p))return false;
  if(w.classify(p)==World::Class::Air)return true;
  const int more=dig(p);cost+=more;return more>0;
 };
 for(int x=1;x<=2;++x)for(int y=1;y<=3;++y){
  if(!open(f.at(x,y),result.cost)||result.cost>=most)return {};
  result.room.push_back(f.at(x,y));
 }
 // Level with the opening, or one lower with a jump up into it.
 int best=1000;std::vector<BlockPos> way;
 for(int side:{-1,1})for(int floor:{0,-1}){
  std::vector<BlockPos> cells;int cost=0;bool good=true;
  const auto beside=[&](int x,int y){auto p=f.at(x,y);(f.alongX?p.z:p.x)+=side;return p;};
  for(int x=1;x<=2&&good;++x){
   good=terrain14::fullSupport26(w,beside(x,floor));
   for(int y=floor+1;y<=2&&good;++y){good=open(beside(x,y),cost);cells.push_back(beside(x,y));}
  }
  if(good&&cost<best){best=cost;way=std::move(cells);}
 }
 if(way.empty()||(result.cost+=best)>=most)return {};
 result.room.insert(result.room.end(),way.begin(),way.end());
 return result;
}
inline int missingObsidian(const World& w,const Frame& f){int n=0;for(auto c:construction(f))if(c.item=="obsidian"&&!cellReady(w,c))++n;return n;}
inline bool lavaNear(const World& w,const Frame& f){
 for(int along=-2;along<=5;++along)for(int across=-3;across<=3;++across)for(int up=-2;up<=5;++up){
  const auto n=terrain14::name(w,{f.origin.x+(f.alongX?along:across),f.origin.y+up,f.origin.z+(f.alongX?across:along)});
  if(n=="lava"||n=="flowing_lava")return true;
 }
 return false;
}
// The place near the player that takes the least work.
inline std::optional<Frame> site(const World& w,const BlockPos& feet){
 std::vector<BlockPos> offsets;
 for(int x=-6;x<=6;++x)for(int z=-6;z<=6;++z)for(int y=-2;y<=2;++y)offsets.push_back({x,y,z});
 const auto far=[](const BlockPos& p){return (p.x*p.x+p.z*p.z)/6+std::abs(p.y);};
 std::stable_sort(offsets.begin(),offsets.end(),[&](const auto& a,const auto& b){return far(a)<far(b);});
 std::optional<Frame> best;int least=1000;
 for(const auto& d:offsets)for(bool alongX:{true,false}){
  if(far(d)>=least)return best;
  const Frame f{{feet.x+d.x,feet.y+d.y,feet.z+d.z},alongX};
  auto found=works(w,f,least-far(d));if(!found)continue;
  int cost=found->cost+far(d);
  for(const auto& c:construction(f))if(c.position==feet||c.position==BlockPos{feet.x,feet.y+1,feet.z})cost+=3; // It has to step aside.
  if(cost<least&&lavaNear(w,f))cost+=60; // Any block that is cleared may let it in.
  if(cost<least){least=cost;best=f;}
 }
 return best;
}

}
