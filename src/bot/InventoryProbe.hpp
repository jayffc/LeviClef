#pragma once
#include "SurvivalTasks.hpp"
#include <array>
namespace levibatone::bot::v13 {
struct Slot { std::string item; int count=0; };
struct Snapshot { std::array<Slot,36> slots{}; int size=0; int selectedSlot=-1; v12::Hotbar hotbar{}; v12::Stock stock; };
inline bool holding(const Snapshot& inventory, std::string_view item) {
 const int slot = inventory.selectedSlot;
 return slot >= 0 && slot < 9 && inventory.slots[slot].count > 0 && inventory.slots[slot].item == item;
}
inline bool suitableHeldTool(const Snapshot& inventory,int requestedSlot,const v12::Requirement& required){
 if(required.minimum<=0)return true;
 // 1.26.60 RC3 exposes the selected slot. For older snapshots, keep the
 // weaker pre-existing check that the requested hotbar slot contains the tool.
 if(inventory.selectedSlot<0&&(requestedSlot<1||requestedSlot>9))return false;
 const int slot=inventory.selectedSlot>=0?inventory.selectedSlot:requestedSlot-1;
 if(slot<0||slot>=9)return false;
 const auto& item=inventory.slots[slot];
 return item.count>0&&v12::tier(item.item,required.kind)>=required.minimum;
}
inline std::string armorKind(std::string_view item){
 for(auto kind:{"helmet","chestplate","leggings","boots"})if(item.ends_with(std::string("_")+kind))return kind;
 return {};
}
inline bool preferArmorForRoute(const std::string& candidate,const std::string& current,bool goldBoots){
 if(current.empty())return true;
 if(armorKind(candidate)!=armorKind(current))return false;
 if(goldBoots&&armorKind(candidate)=="boots"){
  if(candidate=="golden_boots")return current!=candidate;
  if(current=="golden_boots")return false;
 }
 return v12::tier(candidate,armorKind(candidate))>v12::tier(current,armorKind(current));
}
inline bool armorItem(std::string_view item){
 for(auto suffix:{"_helmet","_chestplate","_leggings","_boots"})if(item.ends_with(suffix))return true;
 return false;
}
// Room checks use the owned inventory, including all nine hotbar slots.
inline bool hotbarRoom(const Snapshot& s){
 if(s.size<9)return false;
 for(int i=0;i<9;++i)if(s.slots[i].count<=0||s.slots[i].item.empty())return true;
 return false;
}
inline bool inventoryRoom(const Snapshot& s){
 if(s.size<36)return false;
 for(int i=9;i<36;++i)if(s.slots[i].count<=0||s.slots[i].item.empty())return true;
 return false;
}
inline std::string mergeableHotbarStack(const Snapshot& s){
 if(s.size!=36)return {};
 for(int i=0;i<9;++i){
  const auto& stack=s.slots[i];
  const auto& id=stack.item;
  if(id!="stone" && id!="cobblestone" && id!="dirt" && id!="gravel" && id!="sand" &&
     id!="cobbled_deepslate" && id!="netherrack")continue;
  int capacity=0,largest=0;
  for(int j=9;j<36;++j)if(s.slots[j].item==id)capacity+=std::max(0,64-s.slots[j].count);
  for(int j=0;j<9;++j)if(s.slots[j].item==id)largest=std::max(largest,s.slots[j].count);
  // A single quick-move acts on one matching stack. Cover any matching slot.
  if(largest>0 && capacity>=largest)return id;
 }
 return {};
}
// `keep` came last: two things needed in turn must not push each other out for ever.
inline std::string hotbarSpare(const Snapshot& s,std::string_view keep={}){
 std::string result;int best=1000;
 for(int i=0;i<9;++i){
  const auto& item=s.slots[i].item;if(s.slots[i].count<=0||item.empty())continue;
  int rank=30;
  if(item=="dirt"||item=="cobblestone"||item=="stone"||item=="gravel"||item=="sand"||item.ends_with("_seeds"))rank=5;
  if(v12::woodLog(item)||v12::woodPlanks(item)||item=="stick")rank=20;
  if(item=="coal"||item=="charcoal")rank=50;
  if(item=="crafting_table"||item=="furnace"||item=="torch")rank=70;
  if(v12::snack(item)||item=="rotten_flesh")rank=40;
  if(v12::rawMeat(item)||v12::cookedMeat(item)||item=="bread"||item=="baked_potato"||item=="golden_apple"||item=="shield"||item=="bow"||item=="crossbow"||item=="water_bucket")rank=90;
  if(item.ends_with("_spear"))rank=80;
  for(auto kind:{"pickaxe","sword","axe","shovel","hoe"}){
   int tier=v12::tier(item,kind);if(tier<=0)continue;
   rank=std::string_view(kind)=="pickaxe"||std::string_view(kind)=="sword"?95:75;
   // Prefer storing a weaker duplicate tool before useful supplies.
   for(int j=0;j<9;++j)if(j!=i){int other=v12::tier(s.slots[j].item,kind);if(other>tier)rank=1;else if(j<i&&other==tier)rank=std::min(rank,10);}
  }
  if(!keep.empty()&&item==keep)rank=std::max(rank,94);
  if(rank<best){best=rank;result=item;}
 }
 return result;
}
// What may leave the hotbar for a meal: nothing that is of use there, and never
// the last blocks to build with. Empty when there is no such thing.
inline std::string mealSpare(const Snapshot& s){
 const auto block=[](const std::string& i){return i=="cobblestone"||i=="cobbled_deepslate"||i=="stone"||i=="dirt"||i=="netherrack"||i=="blackstone"||v12::woodPlanks(i);};
 int most=-1;std::string wood,spare,again; // The last: one more stack of the blocks that stay.
 for(int i=0;i<9&&i<s.size;++i)if(s.slots[i].count>0&&block(s.slots[i].item)&&(most<0||s.slots[i].count>s.slots[most].count))most=i;
 for(int i=0;i<9&&i<s.size;++i){
  const auto& item=s.slots[i].item;
  if(s.slots[i].count<=0||item.empty()||i==most)continue;
  if(block(item)){(item!=s.slots[most].item?spare:again)=item;continue;}
  if(v12::woodLog(item)||item=="stick"){wood=item;continue;}
  bool tool=false;for(auto kind:{"pickaxe","sword","axe","shovel","hoe"})tool|=v12::tier(item,kind)>0;
  if(tool||v12::snack(item)||item=="rotten_flesh"||v12::rawMeat(item)||v12::cookedMeat(item)||item=="bread"||item=="baked_potato"||item=="golden_apple"||item=="crafting_table"||item=="furnace"||
     item=="torch"||item=="shield"||item=="bow"||item=="crossbow"||item.ends_with("_spear")||item=="arrow"||item.ends_with("bucket")||item=="flint_and_steel"||item=="obsidian"||
     item=="coal"||item=="charcoal"||item=="ender_pearl"||item=="ender_eye"||item.starts_with("blaze_"))continue;
  return item;
 }
 return !spare.empty()?spare:!wood.empty()?wood:again;
}
inline bool conserved(const v12::Stock& before,const v12::Stock& after){
 for(const auto& [item,count]:before)if(v12::quantity(after,item)<count)return false;
 return true;
}
bool readStack(const void* stack,Slot& out);
enum class StackState { Unknown, Empty, Present };
// Only used for furnace emptiness checks. Unknown is not evidence of no item.
StackState readStackState(const void* stack,Slot& out);
// Recipe previews identify a result and do not represent owned inventory stock.
bool readRecipeStack(const void* stack,Slot& out,std::string& diagnostic);
// Call on the game thread only. Never writes into the game inventory.
bool snapshot(const void* player,Snapshot& out,std::string& error);
}
