#pragma once
#include "InventoryProbe.hpp"
#include "Progress21.hpp"
#include <optional>

namespace levibatone::bot::inventorypressure {
// Stone and earth: thrown away beyond what is kept for building.
inline constexpr bool expendable(std::string_view item){
 return item=="cobblestone"||item=="stone"||item=="cobbled_deepslate"||item=="dirt"||item=="netherrack";
}
// Whether anything in there is worth walking back into the monsters that took it.
inline bool precious(const v12::Stock& stock){
 int iron=0;
 for(const auto& [item,n]:stock)if(n>0){
  if(item.starts_with("iron_")||item=="raw_iron"||item=="gold_ingot"||item.starts_with("golden_"))iron+=item.ends_with("_ingot")||item=="raw_iron"?n:3;
  if(item.starts_with("diamond")||item.starts_with("netherite")||item=="obsidian"||item=="ender_pearl"||item=="ender_eye"||item=="blaze_rod"||item=="blaze_powder"||
     item=="shield"||item=="bow"||item=="bucket"||item=="water_bucket"||item=="lava_bucket"||item=="flint_and_steel")return true;
 }
 return iron>=3||v12::quantity(stock,"cooked_food")>=12;
}
// Of no use whatsoever: goes even if the player had it before.
inline bool rubbish(std::string_view item){
 for(const auto name:{"spider_eye","poisonous_potato","andesite","diorite","granite","tuff","calcite","dripstone_block","pointed_dripstone",
                      "basalt","smooth_basalt"})if(item==name)return true;
 return false;
}
// Picked up along the way and of little use to anyone.
inline bool junk(std::string_view item){
 for(const auto name:{"wheat_seeds","beetroot_seeds","melon_seeds","pumpkin_seeds","leather","bone","bone_meal","gunpowder","ink_sac","glow_ink_sac","rabbit_hide",
                      "rabbit_foot","egg","raw_copper","copper_ingot","gravel","sand","red_sand","sandstone","red_sandstone","clay_ball","clay","snowball",
                      "poppy","dandelion","blue_orchid","allium","azure_bluet","cornflower","oxeye_daisy","lily_of_the_valley","sunflower","lilac","rose_bush","peony",
                      "short_grass","tall_grass","fern","large_fern","deadbush","vine","kelp","seagrass","waterlily","cactus","bamboo","reeds","sugar_cane",
                      "brown_mushroom","red_mushroom","moss_block","moss_carpet","mud","magma","soul_sand","soul_soil","crimson_fungus","warped_fungus",
                      "crimson_nylium","warped_nylium","web","amethyst_shard"})if(item==name)return true;
 return rubbish(item)||item.ends_with("_wool")||item.ends_with("_sapling")||item.ends_with("_tulip")||item.ends_with("_leaves");
}
// A wooden or stone tool next to a better one of its kind.
inline bool outclassed(const v12::Stock& stock,const std::string& item){
 for(const auto kind:{"pickaxe","axe","shovel","sword","spear","hoe"})
  if(const int t=v12::tier(item,kind);t==1||t==2){
   for(const auto& [id,n]:stock)if(n>0&&v12::tier(id,kind)>t)return true;
  }
 return false;
}
inline int stackLimit(std::string_view item){
 if(item=="ender_pearl")return 16;
 if(expendable(item)||v12::rawMeat(item)||item=="raw_iron"||item=="raw_gold"||item=="raw_copper"||
    item=="diamond"||item=="coal"||item=="emerald"||item=="flint"||item=="obsidian"||
    item=="blaze_rod"||item=="arrow"||item=="feather"||item=="string"||item=="bone"||
    item=="leather"||item=="redstone"||item=="lapis_lazuli"||item=="quartz"||
    item=="netherrack"||item=="dirt"||item=="sand"||item=="ancient_debris"||v12::woodLog(item)||item=="crafting_table"||item=="furnace"||
    v12::foodValue(item)>0||item=="rotten_flesh"||item=="wheat"||item=="hay_block"||item=="blaze_powder"||item=="ender_eye"||item=="string"||item=="gravel"||item=="nether_brick"||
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
inline int worth(std::string_view item){return rubbish(item)?0:v12::rawMeat(item)?3:expendable(item)?2:1;}
inline constexpr int kNeeded=1<<20; // in `kept`: the task calls for it
// How far to go when the bag is full and the task stands still.
enum class Last { No, Junk /* also what the player owned before */, Blocks /* also the last building blocks */, Cheap /* also what is soon found again */ };
// Tools, weapons and armor lie one to a slot. One of each will do.
inline bool twice(const v12::Stock& stock,const std::string& item){
 if(v12::quantity(stock,item)<(item=="diamond_pickaxe"?v21::diamondPicks+1:2))return false;
 for(const std::string_view end:{"_sword","_spear","_pickaxe","_axe","_shovel","_hoe","_helmet","_chestplate","_leggings","_boots"})if(item.ends_with(end))return true;
 return item=="shield"||item=="bow"||item=="flint_and_steel";
}
// Made again within seconds from stone and wood.
inline bool simple(const std::string& item){
 if(item=="furnace"||item=="crafting_table")return true;
 for(const auto kind:{"pickaxe","axe","shovel","sword","spear","hoe"})if(const int t=v12::tier(item,kind);t==1||t==2)return true;
 return false;
}
// `kept` is what the player owned before the task: none of that goes, except for rubbish.
inline bool spare(const v12::Stock& stock,const std::string& item,int count,int buildingReserve,int cobbleReserve,const v12::Stock* kept,Last last=Last::No){
 const int owned=v12::quantity(stock,item),before=kept?v12::quantity(*kept,item):0;
 if(count<1||owned<count||before>=kNeeded)return false;
 if(rubbish(item))return true;
 if(item=="rotten_flesh")return last!=Last::No||v12::quantity(stock,"cooked_food")>=8; // Until then it is food.
 const bool worn=outclassed(stock,item);
 if(junk(item)||worn||v12::rawMeat(item))return kept&&(owned-count>=before||(last!=Last::No&&junk(item)));
 if(last>=Last::Junk&&twice(stock,item))return true;
 if(last>=Last::Blocks&&v21::buildingBlock(item))return true;
 if(last==Last::Cheap&&v12::cookedMeat(item)&&v12::quantity(stock,"cooked_food")-count>=4)return true; // One slot is enough: the rest comes from the bag.
 if(last==Last::Cheap&&count<=16&&(item=="torch"||item=="coal"||item=="stick"||item=="feather"||v12::woodLog(item)||v12::woodPlanks(item)))return true;
 if(last==Last::Cheap&&simple(item))return true;
 if(!expendable(item)||(item=="cobblestone"&&owned-count<cobbleReserve))return false;
 // Budget for the entire selected stack even if the mapping only drops one item.
 return v21::buildingStock(stock,buildingReserve+count)>=buildingReserve+count;
}
inline bool permits(const v13::Snapshot& bag,const Candidate& candidate,std::string_view wanted,int buildingReserve,int cobbleReserve,const v12::Stock* kept=nullptr,Last last=Last::No){
 if(bag.size!=36||candidate.slot<0||candidate.slot>=9||candidate.item==wanted)return false;
 const auto& slot=bag.slots[candidate.slot];
 if(slot.item!=candidate.item||slot.count!=candidate.count||slot.count<1||slot.count>64)return false;
 return spare(bag.stock,candidate.item,slot.count,buildingReserve,cobbleReserve,kept,last);
}
inline bool sooner(const Candidate& a,const Candidate& b){
 if(worth(a.item)!=worth(b.item))return worth(a.item)<worth(b.item);
 return a.count<b.count||(a.count==b.count&&a.item=="cobblestone"&&b.item!="cobblestone");
}
inline std::optional<Candidate> choose(const v13::Snapshot& bag,std::string_view wanted,int buildingReserve,int cobbleReserve,const v12::Stock* kept=nullptr,Last last=Last::No){
 std::optional<Candidate> best;
 // A tool stays until the better one is on the hotbar too.
 const auto needed=[&](const std::string& item){
  if(!outclassed(bag.stock,item))return false;
  for(const auto kind:{"pickaxe","axe","shovel","sword","spear","hoe"})if(const int t=v12::tier(item,kind);t>0)
   for(int i=0;i<9;++i)if(bag.slots[i].count>0&&v12::tier(bag.slots[i].item,kind)>t)return false;
  return true;
 };
 for(int i=0;i<9;++i){
  Candidate option{i,bag.slots[i].item,bag.slots[i].count};
  if(!needed(option.item)&&permits(bag,option,wanted,buildingReserve,cobbleReserve,kept,last)&&(!best||sooner(option,*best)))best=std::move(option);
 }
 return best;
}
// The same for the part of the bag that has to come to the hotbar first.
inline std::optional<Candidate> stored(const v13::Snapshot& bag,std::string_view wanted,int buildingReserve,int cobbleReserve,const v12::Stock* kept=nullptr,Last last=Last::No){
 std::optional<Candidate> best;
 const auto handy=[&](const std::string& item){for(int i=0;i<9;++i)if(bag.slots[i].count>0&&bag.slots[i].item==item)return true;return false;};
 if(bag.size==36)for(int i=9;i<36;++i){
  Candidate option{i,bag.slots[i].item,bag.slots[i].count};
  // With a stack of it on the hotbar already none would be brought.
  if(!option.item.empty()&&option.item!=wanted&&!handy(option.item)&&spare(bag.stock,option.item,option.count,buildingReserve,cobbleReserve,kept,last)&&(!best||sooner(option,*best)))best=std::move(option);
 }
 return best;
}
// How many slots would be free if everything of no use were gone.
inline int loads(const v13::Snapshot& bag,int buildingReserve,int cobbleReserve,const v12::Stock* kept=nullptr){
 if(bag.size!=36)return 0;
 auto stock=bag.stock;int n=0;
 for(const auto& slot:bag.slots)if(slot.count>0&&spare(stock,slot.item,slot.count,buildingReserve,cobbleReserve,kept)){stock[slot.item]-=slot.count;++n;}
 return n;
}
inline int freeSlots(const v13::Snapshot& bag){
 int n=0;for(int i=0;i<bag.size&&i<36;++i)n+=bag.slots[i].count<=0;
 return n;
}
struct Discard {
 enum class Phase { Idle, Selecting, Held, Again, Verify, Manual };
 Phase phase=Phase::Idle;
 int ticks=0,attempts=0;
 int sent=0,burst=1;bool proven=false; // presses since the last look; once one has worked several go without a look in between
  bool whole=false,control=false; // the stack in one go, with Ctrl held one tick before
 bool retryWhenStoneMoves=false;
 bool tidy=false; // in good time, and the whole stack
 Last last=Last::No;
 Candidate candidate;
 v12::Stock before;
 std::optional<float> heading;float pitch=0;int turning=0; // thrown that way
 void reset(){*this={};}
 void waitManually(){phase=Phase::Manual;ticks=0;}
 int gone(const v13::Snapshot& after) const {
  if(candidate.slot<0||candidate.slot>=9)return 0;
  const auto& slot=after.slots[candidate.slot];
  return candidate.count-(slot.item==candidate.item?slot.count:0);
 }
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
