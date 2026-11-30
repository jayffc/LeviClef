#pragma once
#include "SurvivalTasks.hpp"
namespace levibatone::bot::v21 {
inline v12::Need next(const v12::Stock& s,const v12::Hotbar& h,const std::string& goal,int n){
 using P=std::pair<std::string,int>;
 if(goal=="food"){
  int missing=std::max(0,n-v12::quantity(s,"cooked_food"));
  if(!missing)return {"have",goal,n,""};
  if(v12::quantity(s,"iron_sword")<1)return v12::next(s,h,"iron_sword",1);
  for(const auto& [raw,cooked]:std::vector<std::pair<std::string,std::string>>{
      {"beef","cooked_beef"},{"porkchop","cooked_porkchop"},
      {"mutton","cooked_mutton"},{"chicken","cooked_chicken"}}){
   int available=v12::quantity(s,raw);
   if(available>0)return v12::next(s,h,cooked,v12::quantity(s,cooked)+std::min(missing,available));
  }
  return {"hunt","raw_food",missing,""};
 }
 if(goal=="netherite_prep"){
  for(const auto& [id,q]:std::vector<P>{{"diamond_pickaxe",1},{"netherite_ingot",1},
      {"smithing_table",1},{"netherite_upgrade_smithing_template",1}})
   if(v12::quantity(s,id)<q)return v12::next(s,h,id,q);
  return {"have",goal,1,""};
 }
 if(goal=="end_prep"){
  auto nether=next(s,h,"nether_prep",1);
  if(nether.action!="have")return nether;
  for(const auto& [id,q]:std::vector<P>{{"diamond_sword",1},{"ender_eye",16},
      {"bow",1},{"arrow",64},{"cobblestone",128}})
   if(v12::quantity(s,id)<q)return v12::next(s,h,id,q);
  return {"have",goal,1,""};
 }
 if(goal!="diamond_route"&&goal!="nether_prep"&&goal!="nether_mine_prep")return v12::next(s,h,goal,n);
 // Refill in batches, with a low watermark to avoid returning after every recipe.
 // Count planks as log equivalents; mixed wood species are interchangeable here.
 const int wood=v12::quantity(s,"wood_log")*4+v12::quantity(s,"wood_planks");
 if(wood<8)return v12::next(s,h,"wood_log",std::max(1,(64-v12::quantity(s,"wood_planks")+3)/4));
 std::vector<P> needs={{"wooden_pickaxe",1},{"stone_pickaxe",1},{"torch",32},{"iron_pickaxe",1}};
 // Existing higher-tier pickaxes satisfy earlier milestones, avoiding waste.
 for(auto& [id,q]:needs){if(id=="torch"&&v12::quantity(s,id)>=4)continue;int tier=v12::tier(id,"pickaxe");if(tier&&v12::availableTier(h,s)>=tier)continue;
  if(v12::quantity(s,id)<q)return v12::next(s,h,id,q);}
 if(goal=="diamond_route")return v12::next(s,h,"diamond",n);
 std::vector<P> prep={{"iron_sword",1},{"shield",1},{"iron_helmet",1},{"iron_chestplate",1},{"iron_leggings",1},{"iron_boots",1},{"diamond_pickaxe",1},{"bucket",1},{"flint_and_steel",1}};
 auto food=next(s,h,"food",16);
 if(food.action!="have")return food;
 prep.push_back({"golden_boots",1});
 prep.push_back({"cobblestone",64});
 if(goal=="nether_mine_prep")prep.push_back({"obsidian",10});
 for(auto& [id,q]:prep)if(v12::quantity(s,id)<q)return v12::next(s,h,id,q);
 return {"have",goal,1,""};
}
inline std::string query(const std::string& i){
 if(i=="wood_planks"||i=="oak_planks")return "BUAS";
 if(i=="stick")return "GRAVETO";if(i=="torch")return "TOCHA";
 if(i=="crafting_table")return "BANCADA";if(i=="furnace")return "FORNALHA";
 if(i=="golden_boots")return "BOTAS DE OURO";
 if(i=="blaze_powder")return "PO DE BLAZE";
 if(i=="ender_eye")return "OLHO DO ENDER";
 if(i=="netherite_ingot")return "BARRA DE NETHERITA";
 if(i=="smithing_table")return "BANCADA DE FERRARIA";
 if(i=="bow")return "ARCO";
 if(i=="arrow")return "FLECHA";
 if(i=="bucket")return "BALDE";if(i=="shield")return "ESCUDO";if(i=="flint_and_steel")return "ISQUEIRO";
 if(i=="iron_helmet")return "CAPACETE DE FERRO";if(i=="iron_chestplate")return "PEITORAL DE FERRO";
 if(i=="iron_leggings")return "CAL";if(i=="iron_boots")return "BOTAS DE FERRO";
 for(auto [prefix,pt]:std::vector<std::pair<std::string,std::string>>{{"wooden_","MADEIRA"},{"stone_","PEDRA"},{"iron_","FERRO"},{"diamond_","DIAMANTE"}}){
  if(i==prefix+"pickaxe")return "PICARETA DE "+pt;if(i==prefix+"sword")return "ESPADA DE "+pt;}
 return {};
}
inline bool buildingBlock(const std::string& i){return i=="cobblestone"||i=="cobbled_deepslate"||i=="stone"||i=="dirt"||i=="netherrack"||i=="blackstone"||v12::woodPlanks(i);}
}
