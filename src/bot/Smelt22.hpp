#pragma once
#include "InventoryProbe.hpp"
namespace levibatone::bot::v22 {
inline constexpr std::array<const char*,3> furnaceSlots{
 "furnace_ingredient_items","furnace_fuel_items","furnace_output_items"
};
inline std::array<std::string,3> expectedLeftovers(const std::string& input,const std::string& result){
 return {input,"coal",result};
}

inline std::string ingredient(const std::string& result){
 if(result=="cooked_beef")return "beef";
 if(result=="cooked_porkchop")return "porkchop";
 if(result=="cooked_mutton")return "mutton";
 if(result=="cooked_chicken")return "chicken";
 if(result=="netherite_scrap")return "ancient_debris";
 if(result=="iron_ingot")return "raw_iron";
 if(result=="gold_ingot")return "raw_gold";
 if(result=="copper_ingot")return "raw_copper";
 return {};
}
inline int slot(const v13::Snapshot& snap,const std::string& item){
 for(int i=0;i<snap.size&&i<36;++i)if(snap.slots[i].item==item&&snap.slots[i].count>0)return i;
 return -1;
}
using v12::kFurnaces;using v12::furnacesFor;
inline int fuelFor(int n){n=std::max(0,n);return n/8+(n%8!=0);}
struct TransferSource {
 bool hotbar=true, triedOther=false;
 void start(int inventorySlot){hotbar=inventorySlot<9;triedOther=false;}
 const char* collection()const{return hotbar?"hotbar_items":"inventory_items";}
 bool tryOther(){
  if(triedOther)return false;
  triedOther=true;hotbar=!hotbar;return true;
 }
};
// Send one coal per operation: the native bridge handles a single stack at a time.
inline int fuelRequest(int wanted,int sent){return sent<fuelFor(wanted)?1:0;}
inline constexpr int kNoOutput=700; // ticks; one item takes 200, more on a slow server
// Pocket GUI profile, in screenshot units. Grid parameters are adjustable.
inline std::pair<int,int> slotPoint(int i,int x,int y,int dx,int cols,int hy){
 if(i<0||i>=36)return {-1,-1};
 if(i<9)return {534+72*i,hy};
 i-=9;return {x+(i%cols)*dx,y+(i/cols)*dx};
}
inline bool movedOnly(const v12::Stock& before,const v12::Stock& after,const std::string& item){
 if(v12::quantity(after,item)>=v12::quantity(before,item))return false;
 for(auto& [id,q]:before)if(id!=item&&v12::quantity(after,id)<q)return false;
 return true;
}
}
