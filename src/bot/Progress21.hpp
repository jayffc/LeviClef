#pragma once
#include "SurvivalTasks.hpp"
namespace levibatone::bot::v21 {
inline bool satisfied(const v12::Stock& s,const v12::Hotbar& h,const std::string& id,int n){
 if(v12::quantity(s,id)>=n)return true;
 if(n!=1||id=="golden_boots")return false;
 if(id=="bucket")return v12::quantity(s,"water_bucket")+v12::quantity(s,"lava_bucket")>0;
 for(auto kind:{"pickaxe","sword","axe","shovel","hoe","helmet","chestplate","leggings","boots"}){
  const int required=v12::tier(id,kind);if(required>0&&v12::availableTier(h,s,kind)>=required)return true;
 }
 return false;
}
inline bool buildingBlock(const std::string& i){return i=="cobblestone"||i=="cobbled_deepslate"||i=="stone"||i=="dirt"||i=="netherrack"||i=="blackstone"||v12::woodPlanks(i);}
// Meals: a few for the start, a bag full for the Nether, where every wound costs some.
inline constexpr int firstFoodTarget=8,netherFoodLow=16,netherFoodTarget=28;
inline constexpr int endEyeTarget=20,endArrowTarget=64,endFoodTarget=16,endBlockTarget=128;
inline int buildingStock(const v12::Stock& s,int cap=endBlockTarget){
 int count=0;
 for(const auto& [id,n]:s)if(n>0&&buildingBlock(id))count+=std::min(n,cap-count);
 return count;
}
struct EndIngredients {
 int eyesMissing,powderMissing,rodsNeeded,pearlsMissing;
};
inline EndIngredients endIngredients(const v12::Stock& s){
 const int eyes=std::max(0,endEyeTarget-v12::quantity(s,"ender_eye"));
 const int powder=std::max(0,eyes-v12::quantity(s,"blaze_powder"));
 return {eyes,powder,(powder+1)/2,std::max(0,eyes-v12::quantity(s,"ender_pearl"))};
}
inline bool preferGoldBoots(const std::string& goal,int dimension,const v12::Stock& stock){
 if(goal=="nether_prep"||goal=="nether_mine_prep")return true;
 return goal=="end_prep"&&(dimension==1||(dimension==0&&
        v12::quantity(stock,"blaze_rod")<endIngredients(stock).rodsNeeded));
}
inline bool relevantEndPrepTool(const v12::Need& step,std::string_view kind){
 if(step.action=="hunt")return kind=="sword";
 if(step.action=="cast")return kind=="pickaxe";
 if(step.action=="mine")return v12::requirement(step.item).kind==kind;
 return false;
}
inline v12::Need next(const v12::Stock& s,const v12::Hotbar& h,const std::string& goal,int n,int dimension=0,bool endPearlsOverworld=false,bool existingNetherFrame=false,bool frugal=false,bool endOpen=false){
 using P=std::pair<std::string,int>;
 if(dimension<0||dimension>2)return {"unsupported","unknown_dimension",1,""};
 if(goal.starts_with("hunt_")){
  const auto drop=goal.substr(5);const int missing=std::max(0,n-v12::quantity(s,drop));
  if(!missing)return {"have",goal,n,""};
  const auto profile=huntTarget(drop);
  if(profile.types.empty())return {"unsupported",drop,missing,""};
  if(v12::availableTier(h,s,"sword")<huntSwordTier(profile))
   return v12::next(s,h,profile.hostile?"iron_sword":"wooden_sword",1);
  return {"hunt",drop,missing,""};
 }
 if(goal=="food"){
  int missing=std::max(0,n-v12::quantity(s,"cooked_food"));
  if(!missing)return {"have",goal,n,""};
  for(const auto& [raw,cooked]:std::vector<std::pair<std::string,std::string>>{
      {"beef","cooked_beef"},{"porkchop","cooked_porkchop"},
      {"mutton","cooked_mutton"},{"chicken","cooked_chicken"}}){
   int available=v12::quantity(s,raw);
   if(available>0&&dimension==1){
    // Never plan mining Overworld fuel or furnace materials in the Nether.
    const int coal=std::min(v12::quantity(s,"coal"),(missing+7)/8);
    if(coal<1||v12::quantity(s,"furnace")<1)return {"portal","overworld",1,"nether_portal"};
    available=std::min(available,coal*8);
   }
   if(available>0)return v12::next(s,h,cooked,v12::quantity(s,cooked)+std::min(missing,available));
  }
  if(dimension==1)return {"portal","overworld",1,"nether_portal"};
  if(v12::availableTier(h,s,"sword")<1)return v12::next(s,h,"wooden_sword",1);
  return {"hunt","raw_food",missing,""};
 }
 if(dimension==1&&(goal=="nether_prep"||goal=="nether_mine_prep"||goal=="diamond_route")){
  const auto overworld=next(s,h,goal,n,0,false,false,frugal);
  if(overworld.action=="have")return overworld;
  return {"portal","overworld",1,"nether_portal"};
 }
 if(goal=="netherite_prep"){
  if(dimension==2)return {"unsupported","overworld_or_nether_required",1,""};
  if(dimension==1&&(v12::availableTier(h,s)<4||(v12::quantity(s,"netherite_ingot")<1&&(v12::quantity(s,"gold_ingot")<4||v12::quantity(s,"coal")<1))))return {"portal","overworld",1,"nether_portal"};
  if(dimension==0){
   if(v12::availableTier(h,s)<4)return v12::next(s,h,"diamond_pickaxe",1);
   if(v12::quantity(s,"netherite_ingot")<1&&v12::quantity(s,"gold_ingot")<4)return v12::next(s,h,"gold_ingot",4);
   if(v12::quantity(s,"netherite_ingot")<1&&v12::quantity(s,"coal")<1)return v12::next(s,h,"coal",1);
   if(v12::quantity(s,"netherite_ingot")<1&&v12::quantity(s,"ancient_debris")+v12::quantity(s,"netherite_scrap")<4)return {"portal","nether",1,"nether_portal"};
  }
  for(const auto& [id,q]:std::vector<P>{{"diamond_pickaxe",1},{"netherite_ingot",1},
      {"smithing_table",1},{"netherite_upgrade_smithing_template",1}})
   if(!satisfied(s,h,id,q))return v12::next(s,h,id,q);
  return {"have",goal,1,""};
 }
 if(goal=="end_prep"){
  if(dimension==2)return {"unsupported","prepare_before_entering_end",1,""};
  const auto ingredients=endOpen?EndIngredients{0,0,0,0}:endIngredients(s); // The portal is lit: no more eyes.
  const bool stillNeedRods=v12::quantity(s,"blaze_rod")<ingredients.rodsNeeded;
  const v12::Need returnHome{"portal","overworld",1,"nether_portal"};
  if(dimension==1){
   // Once Nether loot is in hand, prioritize leaving instead of stopping to regear.
   if(!stillNeedRods&&(!ingredients.pearlsMissing||endPearlsOverworld))return returnHome;
   if(v12::availableTier(h,s,"sword")<3)return returnHome;
   if(v12::quantity(s,"cooked_food")<4)return next(s,h,"food",8,dimension);
   if(stillNeedRods)return v12::next(s,h,"blaze_rod",ingredients.rodsNeeded);
   return v12::next(s,h,"ender_pearl",ingredients.eyesMissing);
  }
  if(stillNeedRods){
   const auto nether=next(s,h,"nether_prep",1,dimension,false,existingNetherFrame,frugal);
   if(nether.action!="have")return nether;
   return {"portal","nether",1,"nether_portal"};
  }

  // Pearls are available in the Overworld. Don't plan another Nether trip
  // once the blaze powder, owned rods and already crafted eyes cover the goal.
  if(ingredients.pearlsMissing){
   if(v12::quantity(s,"cooked_food")<(frugal?4:8))return next(s,h,"food",frugal?4:endFoodTarget,dimension);
   return v12::next(s,h,"ender_pearl",ingredients.eyesMissing);
  }
  if(ingredients.eyesMissing)return v12::next(s,h,"ender_eye",endEyeTarget);
  const std::pair<const char*,int> kit[]={{"iron_sword",1},{"shield",1},{"iron_helmet",1},{"iron_chestplate",1},
       {"iron_leggings",1},{"iron_boots",1},{"bow",1},{"arrow",endArrowTarget}};
  for(const auto& [id,count]:kit)
   if(!satisfied(s,h,id,count)){
   auto step=v12::next(s,h,id,count);
   if(step.action=="hunt"&&huntTarget(step.item).hostile&&v12::quantity(s,"cooked_food")<4)
    return next(s,h,"food",8,dimension);
   return step;
  }
  if(v12::quantity(s,"cooked_food")<(frugal?4:endFoodTarget))return next(s,h,"food",endFoodTarget,dimension);
  const int missingBlocks=endBlockTarget-buildingStock(s);
  if(missingBlocks>0)return v12::next(s,h,"cobblestone",v12::quantity(s,"cobblestone")+missingBlocks);
  return {"have",goal,1,""};
 }
 if(goal!="diamond_route"&&goal!="nether_prep"&&goal!="nether_mine_prep")return v12::next(s,h,goal,n);
 // Refill in batches, with a low watermark to avoid returning after every recipe.
 // Count planks as log equivalents; mixed wood species are interchangeable here.
 const int wood=v12::quantity(s,"wood_log")*4+v12::quantity(s,"wood_planks");
 if(wood<8)return v12::next(s,h,"wood_log",std::max(1,(64-v12::quantity(s,"wood_planks")+3)/4));
 if(goal!="diamond_route"&&v12::quantity(s,"cooked_food")<4)return next(s,h,"food",firstFoodTarget,dimension);
 std::vector<P> needs={{"wooden_pickaxe",1},{"stone_pickaxe",1},{"iron_pickaxe",1}};
 // Existing higher-tier pickaxes satisfy earlier milestones, avoiding waste.
 for(auto& [id,q]:needs){int tier=v12::tier(id,"pickaxe");if(tier&&v12::availableTier(h,s)>=tier)continue;
  if(!satisfied(s,h,id,q))return v12::next(s,h,id,q);}
 if(goal=="diamond_route")return v12::next(s,h,"diamond",n);
 std::vector<P> prep={{"iron_sword",1},{"shield",1},{"iron_helmet",1},{"iron_chestplate",1},{"iron_leggings",1},{"iron_boots",1}};
 if(!existingNetherFrame||goal=="nether_mine_prep")prep.push_back({"diamond_pickaxe",1});
 prep.insert(prep.end(),{{"bucket",1},{"flint_and_steel",1},{"golden_boots",1}});
 if(goal=="nether_mine_prep")prep.push_back({"obsidian",10});
 for(auto& [id,q]:prep)if(!satisfied(s,h,id,q))return v12::next(s,h,id,q);
 const int missing=64-buildingStock(s,64);
 if(missing>0)return v12::next(s,h,"cobblestone",v12::quantity(s,"cobblestone")+missing);
 // Now that there is armor to hunt in. Whatever is in the bag gets cooked, too.
 const int meals=v12::quantity(s,"cooked_food"),raw=v12::quantity(s,"raw_food");
 if((meals<netherFoodLow&&!frugal)||(meals<netherFoodTarget&&raw>=3))
  return next(s,h,"food",frugal?std::min(netherFoodTarget,meals+raw):netherFoodTarget,dimension);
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
}
