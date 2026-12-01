#pragma once
#include <algorithm>
#include <optional>
#include <vector>
#include "World.hpp"
#include "Terrain14.hpp"
namespace levibatone::bot {
// Bounded breadcrumbs from observed player positions, never a reversed jump list.
// Each return waypoint still goes through live pathfinding and terrain checks.
class ReturnRoute {
 std::vector<BlockPos> points;
 std::optional<std::size_t> cursor;
 const void* dimension=nullptr;
 bool exhausted=false;
 static int distance(const BlockPos& a,const BlockPos& b){return std::abs(a.x-b.x)+std::abs(a.y-b.y)+std::abs(a.z-b.z);}
public:
 void clear(){points.clear();cursor.reset();dimension=nullptr;exhausted=false;}
 void record(const BlockPos& p,const void* source,bool outside){
  if(source!=dimension){clear();dimension=source;}
  if(cursor)return;
  exhausted=false;
  if(outside){points.clear();points.push_back(p);return;}
  if(!points.empty()&&distance(points.back(),p)<3)return;
  auto old=std::find(points.begin(),points.end(),p);
  if(old!=points.end()){points.erase(old+1,points.end());return;}
  if(points.size()==512)points.erase(points.begin());
  points.push_back(p);
 }
 std::optional<BlockPos> retreat(const BlockPos& feet){
  if(points.empty()||exhausted)return {};
  if(!cursor)cursor=points.size()-1;
  while(distance(points[*cursor],feet)<=1){if(*cursor==0){cursor.reset();exhausted=true;return {};}--*cursor;}
  return points[*cursor];
 }
 void skipBlocked(const BlockPos& waypoint){
  if(!cursor || points[*cursor]!=waypoint)return;
  if(*cursor==0){abandon();return;}
  --*cursor;
 }
 void abandon(){cursor.reset();exhausted=true;}
 void finish(){cursor.reset();exhausted=false;}
 std::size_t size()const{return points.size();}
};
inline bool openToSky(const World& world,const BlockPos& feet){
 if(feet.y < -64||feet.y>=319)return false;
 for(int y=feet.y+2;y<320;++y){
  BlockPos p{feet.x,y,feet.z};const auto c=world.classify(p);
  if(c==World::Class::Air||c==World::Class::Passable)continue;
  const auto name=terrain14::name(world,p);
  if(name=="leaves"||name=="leaves2"||name.ends_with("_leaves"))continue;
  return false;
 }
 return true;
}
}
