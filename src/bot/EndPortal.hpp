#pragma once
#include <array>
#include <optional>
#include "Terrain14.hpp"
namespace levibatone::bot::endportal {
inline std::array<BlockPos,12> frames(const BlockPos& c){
 std::array<BlockPos,12> result{};int n=0;
 for(int d=-1;d<=1;++d){result[n++]={c.x+d,c.y,c.z-2};result[n++]={c.x+d,c.y,c.z+2};result[n++]={c.x-2,c.y,c.z+d};result[n++]={c.x+2,c.y,c.z+d};}
 return result;
}
inline bool ring(const World& w,const BlockPos& c){for(auto p:frames(c))if(terrain14::name(w,p)!="end_portal_frame")return false;return true;}
inline bool active(const World& w,const BlockPos& c){
 if(!ring(w,c))return false;
 for(int x=-1;x<=1;++x)for(int z=-1;z<=1;++z)if(terrain14::name(w,{c.x+x,c.y,c.z+z})!="end_portal")return false;
 return true;
}
inline std::optional<BlockPos> find(const World& w,const BlockPos& feet){
 for(int y=-3;y<=1;++y)for(int x=-6;x<=6;++x)for(int z=-6;z<=6;++z){BlockPos c{feet.x+x,feet.y+y,feet.z+z};if(ring(w,c))return c;}
 return {};
}
inline bool stand(const World& w,const BlockPos& p){
 const auto foot=w.classify(p),head=w.classify({p.x,p.y+1,p.z});
 return (foot==World::Class::Air||foot==World::Class::Passable)&&(head==World::Class::Air||head==World::Class::Passable)&&w.canWalkOn({p.x,p.y-1,p.z})&&!terrain14::hazard(w,{p.x,p.y-1,p.z});
}
enum class EyeChange{None,Inserted,Unexpected};
inline EyeChange eyeChange(int before,int after,const void* oldBlock,const void* newBlock){
 if(before==after)return EyeChange::None;
 if(before-after==1&&oldBlock&&newBlock&&oldBlock!=newBlock)return EyeChange::Inserted;
 return EyeChange::Unexpected;
}
}
