#pragma once
#include <algorithm>
#include <optional>
#include <utility>
#include <vector>
#include "Terrain14.hpp"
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
class FoodRegions {
 std::vector<std::pair<int,int>> visited;
 static int chunk(int n){return n>=0?n/16:(n+1)/16-1;}
public:
 void clear(){visited.clear();}
 std::optional<BlockPos> next(const BlockPos& feet){
  const auto current=std::pair{chunk(feet.x),chunk(feet.z)};
  if(std::find(visited.begin(),visited.end(),current)==visited.end())visited.push_back(current);
  if(visited.size()>=64)return {};
  for(int radius=1;radius<=4;++radius)for(auto d:std::vector<std::pair<int,int>>{{1,0},{0,1},{-1,0},{0,-1},{1,1},{-1,1},{-1,-1},{1,-1}}){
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
