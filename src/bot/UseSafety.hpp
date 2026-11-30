#pragma once
#include <string_view>
namespace levibatone::bot {
inline bool opensInterface(std::string_view name){
 for(auto id:{"crafting_table","furnace","lit_furnace","blast_furnace","smoker","chest","trapped_chest","ender_chest","barrel","hopper","dispenser","dropper","brewing_stand","anvil","smithing_table","enchanting_table","stonecutter_block","cartography_table","loom","grindstone"})if(name==id)return true;
 return name.ends_with("_shulker_box")||name.ends_with("_bed")||name=="bed"||name.ends_with("_door");
}
}
