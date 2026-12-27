#pragma once
#include <string_view>
namespace levibatone::bot {
// A food-use press must not first interact with the targeted block.
inline bool interceptsFoodUse(std::string_view name){
 if(name.starts_with("minecraft:"))name.remove_prefix(10);
 if(name.empty())return true; // Unknown block, not verified safe.
 for(auto id:{"crafting_table","furnace","lit_furnace","blast_furnace","smoker","chest","trapped_chest","ender_chest","barrel","hopper","dispenser","dropper","brewing_stand","anvil","smithing_table","enchanting_table","stonecutter_block","cartography_table","loom","grindstone","wooden_door","trapdoor","fence_gate","lever","cake","candle_cake","bell","note_block","jukebox","lectern","composter","respawn_anchor","beacon","decorated_pot","chiseled_bookshelf","crafter"})if(name==id)return true;
 return name.ends_with("_shulker_box")||name.ends_with("_bed")||name=="bed"||name.ends_with("_door")||name.ends_with("_trapdoor")||name.ends_with("_fence_gate")||
        name.ends_with("_button")||name.ends_with("_campfire")||name=="campfire"||name.ends_with("_candle_cake");
}
// Portals are looked through: nothing happens when they are used.
inline bool letsFoodUseThrough(std::string_view name){return name=="portal"||name=="nether_portal"||name=="end_portal"||name=="water"||name=="flowing_water";}
inline bool permitsFoodUse(bool hit,bool uncertain,std::string_view name){
 return !uncertain&&(!hit||!interceptsFoodUse(name));
}
}
