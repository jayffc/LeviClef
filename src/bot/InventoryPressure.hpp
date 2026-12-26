#pragma once
#include "InventoryProbe.hpp"
#include "Progress21.hpp"
#include <optional>

namespace levibatone::bot::inventorypressure {
inline constexpr bool expendable(std::string_view item){
 return item=="cobblestone"||item=="stone"||item=="cobbled_deepslate";
}
// Picked up along the way and of little use to anyone.
inline bool junk(std::string_view item){
 for(const auto name:{"rotten_flesh","spider_eye","poisonous_potato","wheat_seeds","beetroot_seeds","melon_seeds","pumpkin_seeds",
                      "leather","bone","andesite","diorite","granite","tuff","calcite","poppy","dandelion"})if(item==name)return true;
 return item.ends_with("_wool")||item.ends_with("_sapling")||item.ends_with("_tulip");
}
inline int stackLimit(std::string_view item){
 if(item=="ender_pearl")return 16;
 if(expendable(item)||v12::rawMeat(item)||item=="raw_iron"||item=="raw_gold"||item=="raw_copper"||
    item=="diamond"||item=="coal"||item=="emerald"||item=="flint"||item=="obsidian"||
    item=="blaze_rod"||item=="arrow"||item=="feather"||item=="string"||item=="bone"||
    item=="leather"||item=="redstone"||item=="lapis_lazuli"||item=="quartz"||
    item=="netherrack"||item=="dirt"||item=="sand"||item=="ancient_debris"||v12::woodLog(item)||item=="crafting_table"||item=="furnace"||
    v12::woodPlanks(item)||item=="stick"||item=="torch"||item=="iron_ingot"||item=="gold_ingot")return 64;
 return 0; // Unknown or aggregate; only a genuinely empty slot counts.
}
inline bool hasRoom(const v13::Snapshot& bag,std::string_view wanted,bool hotbarOnly){
 if(bag.size!=36)return false;
 const int limit=hotbarOnly?0:stackLimit(wanted);
 for(int i=0;i<(hotbarOnly?9:36);++i){
  const auto& slot=bag.slots[i];
  if(slot.count==0&&slot.item.empty())return true;
  if(limit>0&&slot.item==wanted&&slot.count>0&&slot.count<limit)return true;
 }
 return false;
}
struct Candidate {int slot=-1;std::string item;int count=0;};
// What to part with first: junk, then spare stone, then raw meat.
inline int worth(std::string_view item){return junk(item)?0:v12::rawMeat(item)?2:1;}
// `kept` is what the player owned before: none of that junk goes.
inline bool permits(const v13::Snapshot& bag,const Candidate& candidate,std::string_view wanted,int buildingReserve,int cobbleReserve,const v12::Stock* kept=nullptr){
 const bool rubbish=kept&&(junk(candidate.item)||v12::rawMeat(candidate.item));
 if(bag.size!=36||candidate.slot<0||candidate.slot>=9||
    !(rubbish||expendable(candidate.item))||candidate.item==wanted)return false;
 const auto& slot=bag.slots[candidate.slot];
 if(slot.item!=candidate.item||slot.count!=candidate.count||slot.count<1||slot.count>64)return false;
 const int owned=v12::quantity(bag.stock,candidate.item);
 if(rubbish)return owned-slot.count>=v12::quantity(*kept,candidate.item);
 if(owned<slot.count||(candidate.item=="cobblestone"&&owned-slot.count<cobbleReserve))return false;
 // Budget for the entire selected stack even if the mapping only drops one item.
 return v21::buildingStock(bag.stock,buildingReserve+slot.count)>=buildingReserve+slot.count;
}
inline std::optional<Candidate> choose(const v13::Snapshot& bag,std::string_view wanted,int buildingReserve,int cobbleReserve,const v12::Stock* kept=nullptr){
 std::optional<Candidate> best;
 for(int i=0;i<9;++i){
  Candidate option{i,bag.slots[i].item,bag.slots[i].count};
  if(!permits(bag,option,wanted,buildingReserve,cobbleReserve,kept))continue;
  const int rank=worth(option.item),bestRank=best?worth(best->item):9;
  if(rank<bestRank||(rank==bestRank&&(option.count<best->count||
     (option.count==best->count&&option.item=="cobblestone"&&best->item!="cobblestone"))))
      best=std::move(option);
 }
 return best;
}
struct Discard {
 enum class Phase { Idle, Selecting, Held, Verify, Manual };
 Phase phase=Phase::Idle;
 int ticks=0,attempts=0;
 bool retryWhenStoneMoves=false;
 Candidate candidate;
 v12::Stock before;
 std::optional<float> heading;int turning=0; // thrown that way
 void reset(){*this={};}
 void waitManually(){phase=Phase::Manual;ticks=0;}
 // Nothing changed yet, the verified slot lost junk, or unexpected changes.
 enum class Outcome { Pending, Progress, Changed };
 Outcome verify(const v13::Snapshot& after) const {
  if(after.size!=36||candidate.slot<0||candidate.slot>=9)return Outcome::Changed;
  const auto& slot=after.slots[candidate.slot];
  if((slot.item!=candidate.item&&(!slot.item.empty()||slot.count!=0))||
     slot.count<0||slot.count>candidate.count)return Outcome::Changed;
  const int delta=candidate.count-slot.count;
  for(const auto& [id,count]:before){
   const int owned=v12::quantity(after.stock,id);
   if(id==candidate.item){if(owned!=count-delta)return Outcome::Changed;}
   else if(owned<count)return Outcome::Changed;
  }
  return delta?Outcome::Progress:Outcome::Pending;
 }
};
}
