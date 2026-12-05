#pragma once
#include <string_view>
#include <vector>
namespace levibatone::bot {
struct HuntTarget {std::vector<int> types;bool surface=true;bool hostile=false;};
inline int huntSwordTier(const HuntTarget& target){return target.hostile?3:1;}
// ActorType reference: https://docs.levimc.org/LeviLamina/api/d2/dfd/ActorType_8h_source.html
// Native actor-filter behavior still requires Minecraft runtime verification.
inline HuntTarget huntTarget(std::string_view item){
 if(item=="raw_food")return {{4875,4876,4877,4874},true,false};
 if(item=="feather"||item=="chicken")return {{4874},true,false};
 if(item=="beef"||item=="leather")return {{4875},true,false};
 if(item=="porkchop")return {{4876},true,false};
 if(item=="mutton")return {{4877},true,false};
 if(item=="ender_pearl")return {{2854},true,true};
 if(item=="blaze_rod")return {{2859},false,true};
 if(item=="string")return {{264995},true,true};
 if(item=="arrow"||item=="bone")return {{1116962},true,true};
 return {};
}
}
