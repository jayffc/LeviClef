// What the names of the game's blocks are taken for. Wrong ones make the bot run
// into something that is there, or walk around something that is not.
#include "bot/World.cpp"
#include <iostream>
#include <stdexcept>
using namespace levibatone::bot;
int main(){try{
 const auto are=[](World::Class expected,std::initializer_list<const char*> names){
  for(const auto* name:names)if(classifyName(name)!=expected)throw std::runtime_error(std::string("wrong class for ")+name+": "+std::to_string(int(classifyName(name))));};
 are(World::Class::Air,{"air"});
 are(World::Class::Solid,{"stone","grass_block","melon_block","hay_block","jungle_leaves","sea_lantern","bookshelf","chiseled_bookshelf","lit_pumpkin","brown_mushroom_block",
  "oak_stairs","crimson_stem","mushroom_stem","chest","glass"});
 are(World::Class::Obstacle,{"cocoa","bamboo","big_dripleaf","lantern","soul_lantern","copper_lantern","waxed_oxidized_copper_lantern","candle","white_candle","candle_cake",
  "red_candle_cake","skeleton_skull","player_head","brewing_stand","bell","amethyst_cluster","small_amethyst_bud","exposed_copper_bars","lightning_rod","waxed_lightning_rod",
  "oak_shelf","chorus_plant","oak_fence","cobblestone_wall","glass_pane","web","portal"});
 are(World::Class::Passable,{"melon_stem","pumpkin_stem","red_shrub","frog_spawn","frame","glow_frame","tube_coral_wall_fan","colored_torch_red","fern","short_grass",
  "bush","leaf_litter","cave_vines_head_with_berries","waterlily","torch","white_carpet","oak_sapling"});
 are(World::Class::Climbable,{"vine","ladder"});
 are(World::Class::Dangerous,{"lava","fire","cactus","pointed_dripstone","sulfur_spike","icicle","sweet_berry_bush"});
 are(World::Class::Unbreakable,{"bedrock"});
 std::cout<<"block classes: passed\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
