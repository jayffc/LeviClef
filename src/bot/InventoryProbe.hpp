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
inline std::string armorKind(std::string_view item){
 for(auto kind:{"helmet","chestplate","leggings","boots"})if(item.ends_with(std::string("_")+kind))return kind;
 return {};
}
inline bool preferArmor(const std::string& candidate,const std::string& current,const std::string& goal){
 if(current.empty())return true;
 if(armorKind(candidate)!=armorKind(current))return false;
 const bool nether=goal=="nether_prep"||goal=="nether_mine_prep"||goal=="end_prep";
 if(nether&&armorKind(candidate)=="boots"){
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
// All drops tracked by the mining preflight are stackable to 64.
inline bool miningDropFits(const Snapshot& s, std::string_view drop) {
 if(s.size!=36 || drop.empty())return false;
 for(const auto& stack:s.slots){
  if(stack.count==0 || (stack.item==drop && stack.count>0 && stack.count<64))return true;
 }
 return false;
}
inline bool reservableSurplus(const Snapshot& s, int slot, std::string_view item, int expected){
 if(s.size!=36 || slot<0 || slot>=9 || expected<1 || expected>64)return false;
 if(item!="cobblestone" && item!="cobbled_deepslate" && item!="stone" &&
    item!="dirt" && item!="netherrack")return false;
 if(s.slots[slot].item!=item || s.slots[slot].count!=expected)return false;
 int elsewhere=0;
 for(int j=0;j<36;++j)if(j!=slot && s.slots[j].item==item)elsewhere+=s.slots[j].count;
 return elsewhere>=128;
}
inline int excessBlockSlot(const Snapshot& s){
 int best=-1;
 for(int i=0;i<9;++i){
  const auto& stack=s.slots[i];
  if((best<0 || stack.count<s.slots[best].count) && reservableSurplus(s,i,stack.item,stack.count))best=i;
 }
 return best;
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
inline std::string hotbarSpare(const Snapshot& s){
 std::string result;int best=1000;
 for(int i=0;i<9;++i){
  const auto& item=s.slots[i].item;if(s.slots[i].count<=0||item.empty())continue;
  int rank=30;
  if(item=="dirt"||item=="cobblestone"||item=="stone"||item=="gravel"||item=="sand"||item.ends_with("_seeds"))rank=5;
  if(v12::woodLog(item)||v12::woodPlanks(item)||item=="stick")rank=20;
  if(item=="coal"||item=="charcoal")rank=50;
  if(item=="crafting_table"||item=="furnace"||item=="torch")rank=70;
  if(v12::rawMeat(item)||v12::cookedMeat(item)||item=="bread"||item=="baked_potato"||item=="golden_apple"||item=="shield"||item=="bow"||item=="crossbow"||item=="water_bucket")rank=90;
  for(auto kind:{"pickaxe","sword","axe","shovel","hoe"}){
   int tier=v12::tier(item,kind);if(tier<=0)continue;
   rank=std::string_view(kind)=="pickaxe"||std::string_view(kind)=="sword"?95:75;
   // Prefer storing a weaker duplicate tool before useful supplies.
   for(int j=0;j<9;++j)if(j!=i){int other=v12::tier(s.slots[j].item,kind);if(other>tier)rank=1;else if(j<i&&other==tier)rank=std::min(rank,10);}
  }
  if(rank<best){best=rank;result=item;}
 }
 return result;
}
inline bool conserved(const v12::Stock& before,const v12::Stock& after){
 for(const auto& [item,count]:before)if(v12::quantity(after,item)<count)return false;
 return true;
}
bool readStack(const void* stack,Slot& out);
// Recipe previews identify a result and do not represent owned inventory stock.
bool readRecipeStack(const void* stack,Slot& out,std::string& diagnostic);
// Call on the game thread only. Never writes into the game inventory.
bool snapshot(const void* player,Snapshot& out,std::string& error);
}
