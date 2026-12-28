#pragma once
#include "HuntTargets.hpp"
#include <array>
#include <string>
#include <string_view>
#include <map>
#include <utility>
#include <vector>
#include <algorithm>
namespace levibatone::bot::v12 {
inline std::string normalize(std::string s) {
    if(s.rfind("minecraft:",0)==0)s.erase(0,10);
    return s;
}
inline bool woodLog(std::string_view s){
    if(s.starts_with("stripped_"))s.remove_prefix(9);
    return s=="log" || s=="log2" || s.ends_with("_log") || s.ends_with("_wood") ||
           s=="crimson_stem" || s=="warped_stem" || s=="crimson_hyphae" || s=="warped_hyphae";
}
inline bool woodPlanks(std::string_view s){return s=="planks"||s.ends_with("_planks");}
inline int tier(const std::string& s,const std::string& kind) {
    if(s=="wooden_"+kind||s=="golden_"+kind)return 1;
    if(s=="stone_"+kind)return 2;
    if(s=="iron_"+kind)return 3;
    if(s=="diamond_"+kind)return 4;
    if(s=="netherite_"+kind)return 5;
    return 0;
}
struct Requirement {std::string kind;int minimum;};
// What players call things in Portuguese, or for short; as a block to dig, or as an item to have.
inline std::string calledBy(std::string word,bool block){
    struct Word {std::string_view name,block,item;};
    static constexpr Word words[]{
        {"melancia","melon_block","melon_slice"},{"melon","melon_block","melon_slice"},{"feno","hay_block","hay_block"},{"comida","food_block","food"},
        {"madeira","wood_log","wood_log"},{"tronco","wood_log","wood_log"},{"arvore","wood_log","wood_log"},{"\u00e1rvore","wood_log","wood_log"},
        {"pedra","stone","cobblestone"},{"pedregulho","cobblestone","cobblestone"},{"terra","dirt","dirt"},{"areia","sand","sand"},
        {"cascalho","gravel","gravel"},{"argila","clay","clay_ball"},{"obsidiana","obsidian","obsidian"},
        {"carvao","coal_ore","coal"},{"carv\u00e3o","coal_ore","coal"},{"ferro","iron_ore","iron_ingot"},{"ouro","gold_ore","gold_ingot"},{"cobre","copper_ore","copper_ingot"},
        {"diamante","diamond_ore","diamond"},{"esmeralda","emerald_ore","emerald"}};
    std::string one=word;if(one.size()>3&&one.ends_with('s'))one.pop_back();
    for(const auto& w:words)if(word==w.name||one==w.name)return std::string(block?w.block:w.item);
    return word;
}
inline std::string miningTarget(std::string block){
    block=normalize(std::move(block));
    // Commands name drops; tool requirements apply to their source blocks.
    if(block=="diamond"||block=="coal"||block=="emerald"||block=="redstone"||block=="quartz"||
       block=="iron"||block=="gold"||block=="copper")return block+"_ore";
    if(block=="raw_iron")block="iron_ore";
    if(block=="raw_gold")block="gold_ore";
    if(block=="raw_copper")block="copper_ore";
    if(block=="lapis"||block=="lapis_lazuli")block="lapis_ore";
    if(block=="nether_quartz_ore")block="quartz_ore";
    return block;
}
inline Requirement requirement(std::string block){
    block=miningTarget(std::move(block));
    if(block=="lit_redstone_ore"||block=="lit_deepslate_redstone_ore")block="redstone_ore";
    if(block.rfind("deepslate_",0)==0)block.erase(0,10);
    if(block=="ancient_debris"||block=="obsidian"||block=="crying_obsidian")return {"pickaxe",4};
    if(block=="diamond_ore"||block=="gold_ore"||block=="redstone_ore"||block=="emerald_ore")return {"pickaxe",3};
    if(block=="iron_ore"||block=="copper_ore"||block=="lapis_ore")return {"pickaxe",2};
    if(block=="granite"||block=="diorite"||block=="andesite"||block=="tuff"||block=="calcite"||block=="blackstone"||block=="basalt"||block=="smooth_basalt"||block=="end_stone"||
       block=="sandstone"||block=="red_sandstone"||block=="hardened_clay"||block.ends_with("_terracotta")||block=="dripstone_block"||block.ends_with("_nylium"))return {"pickaxe",1};
    if(block=="mossy_cobblestone"||block=="sulfur"||block=="cinnabar"||block=="magma"||block=="bone_block"||block=="amethyst_block"||block=="budding_amethyst"||
       block=="packed_ice"||block=="blue_ice"||block=="ice"||block.find("prismarine")!=block.npos||block.starts_with("quartz_")||block.starts_with("polished_")||
       block.starts_with("purpur_")||block.starts_with("end_brick")||block.starts_with("end_stone_brick")||(block.ends_with("_bricks")&&!woodPlanks(block)))return {"pickaxe",1};
    if(block=="furnace"||block=="lit_furnace"||block.starts_with("nether_brick")||block.find("stone_brick")!=block.npos||block=="stonebrick"||block=="mob_spawner"||block=="iron_bars")return {"pickaxe",1};
    if(block=="crafting_table"||block=="melon_block")return {"axe",0};
    if(block=="hay_block")return {"hoe",0};
    if(block=="coal_ore"||block=="stone"||block=="cobblestone"||block=="deepslate"||block=="cobbled_deepslate"||block=="netherrack"||block=="quartz_ore"||block=="nether_quartz_ore"||block=="nether_gold_ore")return {"pickaxe",1};
    if(block=="wood_log"||woodLog(block)||woodPlanks(block))return {"axe",0};
    if(block=="dirt"||block=="coarse_dirt"||block=="sand"||block=="gravel"||block=="grass_block"||
       block=="red_sand"||block=="clay"||block=="mud"||block=="podzol"||block=="mycelium"||block=="dirt_with_roots"||block=="soul_sand"||block=="soul_soil"||
       block=="snow"||block=="snow_layer"||block.ends_with("concrete_powder"))return {"shovel",0};
    if(block=="moss_block"||block=="pale_moss_block")return {"hoe",0};
    return {"",0};
}
using Hotbar=std::array<std::string,9>;
inline int choose(const Hotbar& slots,Requirement r) {
    int best=-1, score=0;
    if(r.kind.empty())return -1;
    for(int i=0;i<9;++i){int t=tier(slots[i],r.kind); if(t>0&&t>=r.minimum&&t>score){best=i+1;score=t;}}
    return best;
}
// Hunger points of what can be eaten as it is, without harm. Golden apples are left to the player.
inline int foodValue(std::string_view id){
    static constexpr std::pair<std::string_view,int> foods[]{
        {"rabbit_stew",10},{"cooked_beef",8},{"cooked_porkchop",8},{"pumpkin_pie",8},{"cooked_mutton",6},{"cooked_chicken",6},{"cooked_salmon",6},
        {"golden_carrot",6},{"mushroom_stew",6},{"beetroot_soup",6},{"cooked_rabbit",5},{"cooked_cod",5},{"bread",5},{"baked_potato",5},
        {"apple",4},{"carrot",3},{"melon_slice",2},{"sweet_berries",2},{"glow_berries",2},{"cookie",2},{"beetroot",1},{"dried_kelp",1}};
    for(const auto& [name,points]:foods)if(id==name)return points;
    return 0;
}
// Filling and ready to eat.
inline bool cookedMeat(std::string_view id){return foodValue(id)>=5;}
// Eaten by the handful.
inline bool snack(std::string_view id){const int points=foodValue(id);return points>0&&points<5;}
// Stands around and only has to be broken: slices of melon, or straw for bread.
inline bool foodBlock(std::string_view id){return id=="melon_block"||id=="hay_block";}
inline bool rawMeat(std::string_view id){
    return id=="beef"||id=="porkchop"||id=="mutton"||id=="chicken";
}
using Stock=std::map<std::string,int>;
// How much a wound is worth: health only returns with 18 of 20 hunger or more.
enum Healing{Unhurt=0,Hurt=1,Badly=2};
// Without wasting any of it; next to nothing for a small wound; whatever it takes for a bad one.
inline bool usableCookedFood(std::string_view id,int hunger,int healing=Unhurt){
    const int points=foodValue(id);
    return points>0&&hunger>=0&&hunger<=(healing>=Badly?17:healing==Hurt?std::min(17,22-points):std::min(14,20-points));
}
// Better than starving, or than a bad wound that does not heal. Cooked it fills
// three times as much, so it is not touched before. Raw chicken makes ill.
inline bool rawMeal(std::string_view id,int hunger,bool hurt){
    return (id=="beef"||id=="porkchop"||id=="mutton")&&hunger>=0&&hunger<=(hurt?17:3);
}
// Zombies leave enough of it, and the hunger it brings costs less than one of its four points.
inline bool foulMeal(std::string_view id,int hunger,int healing=Unhurt){return id=="rotten_flesh"&&hunger>=0&&hunger<=(healing?17:14);}
inline int quantity(const Stock& s,const std::string& item);
struct MealChoice { std::string item; int slot=0; };
inline MealChoice chooseMeal(const Stock& stock,const Hotbar& hotbar,int hunger,bool mayTransfer,int healing=Unhurt,bool hurt=false){
    const auto find=[&](const auto& fits)->MealChoice{
        for(int i=0;i<static_cast<int>(hotbar.size());++i)
            if(const auto it=stock.find(hotbar[i]);it!=stock.end()&&it->second>0&&fits(it->first))return {it->first,i+1};
        if(mayTransfer)for(const auto& [id,count]:stock)if(count>0&&fits(id))return {id,0};
        return {};
    };
    const int meals=quantity(stock,"cooked_food");
    // What is no loss goes first, except where every moment counts.
    const auto small=[&]()->MealChoice{
        const auto worthIt=[&](const std::string& id){return !meals||std::find(hotbar.begin(),hotbar.end(),id)!=hotbar.end()||stock.at(id)>=4;}; // To be fetched from the bag.
        if(meals<8)if(const auto m=find([&](const std::string& id){return foulMeal(id,hunger,healing)&&worthIt(id);});!m.item.empty())return m;
        return find([&](const std::string& id){return snack(id)&&usableCookedFood(id,hunger,healing)&&worthIt(id);});
    };
    if(healing<Badly||hunger>=16)if(const auto m=small();!m.item.empty()&&(healing<Badly||m.slot))return m;
    // Badly hurt the first at hand, else the one that fits best: no steak where a chicken fills up.
    auto meal=find([&](const std::string& id){return cookedMeat(id)&&usableCookedFood(id,hunger,healing);});
    if(healing<Badly&&!meal.item.empty())for(int waste=std::max(0,hunger+foodValue(meal.item)-20);waste>0;--waste)
        if(const auto better=find([&](const std::string& id){return cookedMeat(id)&&usableCookedFood(id,hunger,healing)&&hunger+foodValue(id)-20<waste;});!better.item.empty())meal=better;else break;
    if(!meal.item.empty())return meal;
    if(healing)if(const auto m=small();!m.item.empty())return m;
    if(meals>0)return {};
    return find([&](const std::string& id){return rawMeal(id,hunger,hurt);});
}

// A recipe preview is not proof that its ingredients are owned. Resolve the
// generic plank goal to the exact result supported by a real owned wood stack.
inline std::string plankRecipeFor(const Stock& stock){
 std::string result;int largest=0;
 for(const auto& [raw,count]:stock){
  if(count<=largest)continue;
  std::string_view name=raw;if(name.starts_with("stripped_"))name.remove_prefix(9);
  std::string_view species;
  for(auto suffix:{"_log","_wood","_stem","_hyphae"})if(name.ends_with(suffix)){species=name.substr(0,name.size()-std::string_view(suffix).size());break;}
  for(auto valid:{"oak","spruce","birch","jungle","acacia","dark_oak","mangrove","cherry","pale_oak","crimson","warped"}){
   if(species==valid){result=std::string(species)+"_planks";largest=count;break;}
  }
 }
 // Legacy log/log2 lack species information here; never guess their recipe.
 return result;
}
inline std::string craftRecipeItem(const std::string& requested,const Stock& stock){
 return requested=="wood_planks"?plankRecipeFor(stock):requested;
}
struct Need {std::string action,item;int count;std::string station;};
struct Recipe {int output;std::string station;std::vector<std::pair<std::string,int>> ingredients;};
inline const std::map<std::string,Recipe>& recipes(){
    static const std::map<std::string,Recipe> r{
        {"oak_planks",{4,"inventory",{{"oak_log",1}}}},
        {"wood_planks",{4,"inventory",{{"wood_log",1}}}},
        {"stick",{4,"inventory",{{"wood_planks",2}}}},
        {"torch",{4,"inventory",{{"coal",1},{"stick",1}}}},
        {"crafting_table",{1,"inventory",{{"wood_planks",4}}}},
        {"furnace",{1,"crafting_table",{{"cobblestone",8}}}},
        {"cooked_beef",{1,"furnace",{{"beef",1}}}},
        {"cooked_porkchop",{1,"furnace",{{"porkchop",1}}}},
        {"cooked_mutton",{1,"furnace",{{"mutton",1}}}},
        {"cooked_chicken",{1,"furnace",{{"chicken",1}}}},
        {"wheat",{9,"inventory",{{"hay_block",1}}}},
        {"bread",{1,"crafting_table",{{"wheat",3}}}},
        {"iron_ingot",{1,"furnace",{{"raw_iron",1}}}},
        {"gold_ingot",{1,"furnace",{{"raw_gold",1}}}},
        {"copper_ingot",{1,"furnace",{{"raw_copper",1}}}},
        {"wooden_pickaxe",{1,"crafting_table",{{"wood_planks",3},{"stick",2}}}},
        {"stone_pickaxe",{1,"crafting_table",{{"cobblestone",3},{"stick",2}}}},
        {"iron_pickaxe",{1,"crafting_table",{{"iron_ingot",3},{"stick",2}}}},
        {"diamond_pickaxe",{1,"crafting_table",{{"diamond",3},{"stick",2}}}},
        {"wooden_sword",{1,"crafting_table",{{"wood_planks",2},{"stick",1}}}},
        {"stone_sword",{1,"crafting_table",{{"cobblestone",2},{"stick",1}}}},
        {"wooden_spear",{1,"crafting_table",{{"wood_planks",1},{"stick",2}}}},
        {"stone_spear",{1,"crafting_table",{{"cobblestone",1},{"stick",2}}}},
        {"iron_spear",{1,"crafting_table",{{"iron_ingot",1},{"stick",2}}}},
        {"diamond_spear",{1,"crafting_table",{{"diamond",1},{"stick",2}}}},
        {"stone_shovel",{1,"crafting_table",{{"cobblestone",1},{"stick",2}}}},
        {"iron_sword",{1,"crafting_table",{{"iron_ingot",2},{"stick",1}}}},
        {"iron_helmet",{1,"crafting_table",{{"iron_ingot",5}}}},
        {"iron_chestplate",{1,"crafting_table",{{"iron_ingot",8}}}},
        {"iron_leggings",{1,"crafting_table",{{"iron_ingot",7}}}},
        {"iron_boots",{1,"crafting_table",{{"iron_ingot",4}}}},
        {"shield",{1,"crafting_table",{{"wood_planks",6},{"iron_ingot",1}}}},
        {"bucket",{1,"crafting_table",{{"iron_ingot",3}}}},
        {"flint_and_steel",{1,"inventory",{{"flint",1},{"iron_ingot",1}}}},
        {"golden_boots",{1,"crafting_table",{{"gold_ingot",4}}}},
        {"blaze_powder",{2,"inventory",{{"blaze_rod",1}}}},
        {"ender_eye",{1,"inventory",{{"blaze_powder",1},{"ender_pearl",1}}}},
        {"bow",{1,"crafting_table",{{"stick",3},{"string",3}}}},
        {"arrow",{4,"crafting_table",{{"flint",1},{"stick",1},{"feather",1}}}},
        {"smithing_table",{1,"crafting_table",{{"iron_ingot",2},{"wood_planks",4}}}},
        {"netherite_scrap",{1,"furnace",{{"ancient_debris",1}}}},
        {"netherite_ingot",{1,"crafting_table",{{"netherite_scrap",4},{"gold_ingot",4}}}},
        {"diamond_sword",{1,"crafting_table",{{"diamond",2},{"stick",1}}}}
    };return r;
}
inline std::string mineBlock(const std::string& s){
    if(s=="ancient_debris")return "ancient_debris";if(s=="obsidian")return "obsidian";if(s=="flint")return "gravel";if(s=="raw_iron")return "iron_ore";if(s=="raw_gold")return "gold_ore";if(s=="raw_copper")return "copper_ore";if(s=="diamond")return "diamond_ore";
    if(s=="cobblestone")return "stone";if(s=="coal")return "coal_ore";if(s=="oak_log")return "oak_log";if(s=="wood_log")return "wood_log";if(s=="melon_slice")return "melon_block";return "";
}
// Inventory item expected from an ordinary survival mining target.
inline std::string miningDrop(std::string block){
    block=normalize(block);
    if(block.starts_with("deepslate_") && block.ends_with("_ore"))block.erase(0,10);
    if(block=="iron_ore")return "raw_iron";
    if(block=="gold_ore")return "raw_gold";
    if(block=="copper_ore")return "raw_copper";
    if(block=="diamond_ore")return "diamond";
    if(block=="coal_ore")return "coal";
    if(block=="emerald_ore")return "emerald";
    if(block=="redstone_ore")return "redstone";
    if(block=="lapis_ore")return "lapis_lazuli";
    if(block=="quartz_ore")return "quartz";
    if(block=="deepslate")return "cobbled_deepslate";
    if(block=="gravel")return "flint";
    if(block=="melon_block")return "melon_slice";
    if(block=="hay_block"||block=="food_block")return block;
    if(block=="stone")return "cobblestone";
    if(block=="ancient_debris" || block=="obsidian" || block=="crafting_table" ||
       block=="cobblestone" || block=="cobbled_deepslate" || block=="netherrack" || block=="dirt" || block=="sand" ||
       block=="furnace" || woodLog(block))return block;
    return {};
}
inline int quantity(const Stock& s,const std::string& item){
    auto it=s.find(item);if(it!=s.end())return it->second;
    int n=0;
    if(item=="cooked_food"||item=="raw_food"){
        int points=0; // Six of them make a meal.
        for(const auto& [id,q]:s)if(item=="cooked_food"?cookedMeat(id):rawMeat(id))n+=q;else if(item=="cooked_food")points+=foodValue(id)*q;
        return n+points/6;
    }
    if(item=="food_block")for(const auto& [id,q]:s)if(id=="melon_slice"||id=="hay_block")n+=q;
    if(item=="wood_log"||item=="wood_planks")for(auto& [id,q]:s)
        if(item=="wood_log"?woodLog(id):woodPlanks(id))n+=q;
    return n;
}
inline int availableTier(const Hotbar& h,const Stock& s,const std::string& kind="pickaxe"){int t=0;for(auto& i:h)t=std::max(t,tier(i,kind));for(auto& [i,n]:s)if(n>0)t=std::max(t,tier(i,kind));return t;}
inline bool equipped(const Hotbar& hotbar,const std::string& item){
 if(std::find(hotbar.begin(),hotbar.end(),item)!=hotbar.end())return true;
 for(auto kind:{"pickaxe","sword","axe","shovel","hoe"}){
  const int required=tier(item,kind);if(required>0&&choose(hotbar,{kind,required})>0)return true;
 }
 return false;
}
// One item takes ten seconds: a big batch goes into several furnaces at once.
inline constexpr int kFurnaces=4;
inline int rawMeat(const Stock& s){int n=0;for(const char* raw:{"beef","porkchop","mutton","chicken"})n+=quantity(s,raw);return n;}
inline int furnacesFor(int n){return std::clamp((n+3)/5,1,kFurnaces);}
// Return one actionable dependency, using a scratch copy to avoid double-counting inputs.
inline bool resolve(Stock& s,const Hotbar& h,const std::string& item,int n,Need& out,int depth=0){
    if(depth>24){out={"unsupported",item,n,""};return false;}
    int have=quantity(s,item);if(have>=n){s[item]=have-n;return true;}
    int missing=n-have;auto recipe=recipes().find(item);
    if(recipe==recipes().end()){
        auto block=mineBlock(item);if(block.empty()){
            const auto profile=huntTarget(item);
            const bool hunt=!profile.types.empty();
            const int required=huntSwordTier(profile);
            if(hunt&&availableTier(h,s,"sword")<required){
                Stock copy=s;if(!resolve(copy,h,profile.hostile?"iron_sword":"wooden_sword",1,out,depth+1))return false;
            }
            out={hunt?"hunt":"obtain",item,missing,""};return false;
        }
        auto req=requirement(block);int t=availableTier(h,s);
        if(req.kind=="pickaxe"&&t<req.minimum){
            std::string tool=req.minimum==1?"wooden_pickaxe":req.minimum==2?"stone_pickaxe":req.minimum==3?"iron_pickaxe":"diamond_pickaxe";
            // Tool possession is not consumed by mining.
            Stock copy=s;if(!resolve(copy,h,tool,1,out,depth+1))return false;
            out={"equip",tool,1,"hotbar"};return false;
        }
        if(req.minimum>0&&choose(h,req)<0){std::string tool;int best=0;for(auto& [id,q]:s)if(q>0&&tier(id,"pickaxe")>=req.minimum&&tier(id,"pickaxe")>best){tool=id;best=tier(id,"pickaxe");}out={"equip",tool,1,"hotbar"};return false;}
        out={"mine",block,missing,""};return false;
    }
    const Recipe& r=recipe->second;
    int batches=(missing+r.output-1)/r.output;
    for(auto& [i,q]:r.ingredients)if(!resolve(s,h,i,q*batches,out,depth+1))return false;
    if(r.station!="inventory" && quantity(s,r.station)==0){Stock copy=s;if(!resolve(copy,h,r.station,1,out,depth+1))return false;out={"station",r.station,1,""};return false;}
    // Fuel: one coal smelts eight items; fuel is conservatively requested for this batch.
    if(r.station=="furnace"&&!resolve(s,h,"coal",(batches+7)/8,out,depth+1))return false;
    out={r.station=="furnace"?"smelt":"craft",item,batches*r.output,r.station};return false;
}
inline Need next(Stock s,const Hotbar& h,const std::string& item,int n){
    Need out;if(resolve(s,h,item,n,out))return {"have",item,n,""};return out;
}
}
