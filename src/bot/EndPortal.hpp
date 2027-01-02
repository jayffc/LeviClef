#pragma once
#include <array>
#include <optional>
#include <string_view>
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
// Read-only survey around the current stronghold area. Keep world reads spread
// across ticks and never turn a candidate into a portal until all 12 frames match.
class RingSurvey {
public:
 static constexpr int radius=12, below=24, above=6;
 enum class State { Idle, Searching, Found, Exhausted };
 void start(const BlockPos& feet){anchor=feet;index=0;state=State::Searching;center.reset();}
 void cancel(){state=State::Idle;center.reset();}
 bool active()const{return state==State::Searching;}
 const BlockPos& origin()const{return anchor;}
 const std::optional<BlockPos>& result()const{return center;}
 State tick(const World& world,int candidates=128){
  if(!active())return state;
  constexpr int width=radius*2+1, plane=width*width, levels=below+above+1;
  for(int checked=0;checked<candidates&&index<plane*levels;++checked,++index){
   const int layer=index/plane, horizontal=index%plane;
   const int dy=layer==0?0:layer<=above*2?(layer%2?-((layer+1)/2):layer/2):-(layer-above);
   const BlockPos candidate{anchor.x+horizontal/width-radius,anchor.y+dy,anchor.z+horizontal%width-radius};
   if(candidate.y>=-64&&candidate.y<=319&&ring(world,candidate)){
    center=candidate;state=State::Found;return state;
   }
  }
  if(index>=plane*levels)state=State::Exhausted;
  return state;
 }
private:
 BlockPos anchor{};
 int index=0;
 State state=State::Idle;
 std::optional<BlockPos> center;
};
inline bool stand(const World& w,const BlockPos& p){
 const auto foot=w.classify(p),head=w.classify({p.x,p.y+1,p.z});
 return (foot==World::Class::Air||foot==World::Class::Passable)&&(head==World::Class::Air||head==World::Class::Passable)&&w.canWalkOn({p.x,p.y-1,p.z})&&!terrain14::hazard(w,{p.x,p.y-1,p.z});
}
// Strongholds are of stone bricks: these are the bot's own.
inline bool placed(std::string_view name){
 return name=="dirt"||name=="cobblestone"||name=="cobbled_deepslate"||name=="netherrack"||name=="blackstone"||name.ends_with("_planks");
}
enum class EyeChange{None,Inserted,Unexpected};
inline EyeChange eyeChange(int before,int after,const void* oldBlock,const void* newBlock){
 if(before==after)return EyeChange::None;
 if(before-after==1&&oldBlock&&newBlock&&oldBlock!=newBlock)return EyeChange::Inserted;
 return EyeChange::Unexpected;
}
}
