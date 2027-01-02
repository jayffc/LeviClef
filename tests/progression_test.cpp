#include "bot/Progress21.hpp"
#include "bot/InventoryPressure.hpp"
#include "bot/SupplySession.hpp"
#include "bot/Smelt22.hpp"
#include "bot/BuildPlacement.hpp"
#include "bot/Pickup.hpp"
#include <cassert>
#include <limits>
#include <string_view>
using namespace levibatone::bot;
int main(){
 {
  using namespace inventorypressure;
  v13::Snapshot bag;bag.size=36;
  for(auto& slot:bag.slots)slot={"raw_iron",64};
  bag.stock={{"raw_iron",36*64}};
  const auto put=[&](int slot,std::string item,int count){
   const auto old=bag.slots[slot];bag.stock[old.item]-=old.count;
   if(count)bag.stock[item]+=count;
   bag.slots[slot]={std::move(item),count};
  };
  assert(!hasRoom(bag,"raw_iron",false)&&!choose(bag,"raw_iron",0,0));
  put(15,"spruce_log",63);assert(hasRoom(bag,"spruce_log",false)&&!hasRoom(bag,"oak_log",false));
  put(15,"ancient_debris",63);assert(hasRoom(bag,"ancient_debris",false));
  put(15,"raw_iron",63);
  assert(hasRoom(bag,"raw_iron",false)&&!hasRoom(bag,"raw_iron",true));
  assert(!hasRoom(bag,"raw_gold",false)&&!hasRoom(bag,"raw_food",false));
  put(16,"ender_pearl",16);
  assert(!hasRoom(bag,"ender_pearl",false));
  put(16,"ender_pearl",15);
  assert(hasRoom(bag,"ender_pearl",false));
  put(0,"diamond",1);put(1,"cobblestone",19);put(2,"stone",7);put(3,"cobbled_deepslate",7);
  put(22,"cobblestone",64);put(23,"cobblestone",64);
  put(4,"iron_pickaxe",1);put(5,"ender_eye",1);
  auto plan=choose(bag,"raw_copper",128,24);
  assert(plan&&plan->slot==2&&plan->count==7);
  assert(!choose(bag,"raw_copper",162,24)); // Does not dip below reserve.
  assert(!choose(bag,"raw_copper",200,24));
  assert(choose(bag,"stone",128,24)->slot==3); // Never drop the item being collected.
  assert(!permits(bag,{0,"diamond",1},"raw_copper",0,0));
  assert(!permits(bag,{4,"iron_pickaxe",1},"raw_copper",0,0));
  assert(!permits(bag,{5,"ender_eye",1},"raw_copper",0,0));
  assert(!permits(bag,{1,"cobblestone",19},"raw_copper",128,129));
  const auto full=bag;
  Discard discard;discard.candidate=*plan;discard.before=bag.stock;
  assert(discard.verify(bag)==Discard::Outcome::Pending);
  put(2,"stone",6);
  assert(discard.verify(bag)==Discard::Outcome::Progress);
  bag=full;put(2,"",0);
  assert(discard.verify(bag)==Discard::Outcome::Progress&&hasRoom(bag,"raw_copper",false));
  bag=full;put(2,"sand",7);
  assert(discard.verify(bag)==Discard::Outcome::Changed);
  bag=full;put(4,"",0);
  assert(discard.verify(bag)==Discard::Outcome::Changed);
  // Only reserve-backed stacks in the hotbar may be touched.
  bag=full;put(1,"iron_ingot",64);put(2,"ender_pearl",16);put(3,"stone_axe",1);
  assert(!choose(bag,"raw_copper",0,0));
 }

 {
  v13::Snapshot inventory;
  inventory.slots[0]={"stone",3};
  inventory.slots[1]={"oak_planks",2};
  inventory.selectedSlot=0;
  assert(buildMaterialSelected(inventory,"minecraft:stone"));
  assert(!buildMaterialSelected(inventory,"minecraft:oak_planks"));
  inventory.selectedSlot=1;
  assert(buildMaterialSelected(inventory,"oak_planks"));
  inventory.selectedSlot=-1;
  assert(!buildMaterialSelected(inventory,"oak_planks"));
  inventory.slots[0]={"iron_pickaxe",1};
  const auto ironRequired=v12::requirement("diamond_ore");
  assert(v13::suitableHeldTool(inventory,1,ironRequired));
  inventory.selectedSlot=1;
  assert(!v13::suitableHeldTool(inventory,1,ironRequired));
  inventory.selectedSlot=0;
  assert(v13::suitableHeldTool(inventory,1,ironRequired));
  inventory.slots[0].count=0;
  assert(!v13::suitableHeldTool(inventory,1,ironRequired));
  inventory.slots[0]={"wooden_sword",1};
  assert(v13::suitableHeldTool(inventory,1,{"sword",huntSwordTier(huntTarget("feather"))}));
  assert(!v13::suitableHeldTool(inventory,1,{"sword",huntSwordTier(huntTarget("ender_pearl"))}));
  assert(buildCellOccupiedByPlayer({2,65,4},{2,64,4}));
  assert(!buildCellOccupiedByPlayer({3,65,4},{2,64,4}));
 }
 {
  v12::Hotbar hotbar{};
  hotbar[4]="cooked_porkchop";
  const v12::Stock stocked{{"cooked_chicken",4},{"cooked_porkchop",2}};
  const auto ready=v12::chooseMeal(stocked,hotbar,12,true);
  assert(ready.item=="cooked_porkchop"&&ready.slot==5);
  assert(v12::chooseMeal(stocked,hotbar,14,false).item.empty());
  const auto backup=v12::chooseMeal(stocked,hotbar,14,true);
  assert(backup.item=="cooked_chicken"&&backup.slot==0);
  assert(v12::chooseMeal(stocked,hotbar,15,true).item.empty());
  // A bad wound is worth a meal: health only returns on a full stomach.
  assert(v12::chooseMeal(stocked,hotbar,17,true,v12::Badly).item=="cooked_porkchop");
  assert(v12::chooseMeal(stocked,hotbar,18,true,v12::Badly).item.empty());
  // A small one is not worth a steak that hardly fits, and the one that fits best comes first.
  assert(v12::chooseMeal(stocked,hotbar,17,true,v12::Hurt).item.empty());
  assert(v12::chooseMeal(stocked,hotbar,16,true,v12::Hurt).item=="cooked_chicken");
  assert(v12::chooseMeal(stocked,hotbar,14,true,v12::Hurt).item=="cooked_chicken");
  assert(v12::chooseMeal(stocked,hotbar,13,true).item=="cooked_chicken");
 }
 { // What is no loss goes first, the best where every moment counts, raw meat only when nothing else is left.
  v12::Hotbar hotbar{};hotbar[0]="melon_slice";hotbar[1]="cooked_beef";hotbar[2]="rotten_flesh";hotbar[3]="beef";
  v12::Stock s{{"melon_slice",6},{"cooked_beef",3},{"rotten_flesh",2},{"beef",4}};
  assert(v12::chooseMeal(s,hotbar,12,true).item=="rotten_flesh");
  assert(v12::chooseMeal(s,hotbar,12,true,v12::Badly).item=="cooked_beef");
  s.erase("rotten_flesh");assert(v12::chooseMeal(s,hotbar,12,true).item=="melon_slice");
  s.erase("melon_slice");s.erase("cooked_beef");
  assert(v12::chooseMeal(s,hotbar,8,true).item.empty());                // Cooked it fills three times as much.
  assert(v12::chooseMeal(s,hotbar,8,true,v12::Badly,true).item=="beef");      // Badly hurt.
  assert(v12::quantity({{"melon_slice",9},{"cooked_beef",2}},"cooked_food")==5&&v12::foodValue("golden_apple")==0);
 }
 { // All of iron in one go: mined with the stone pickaxe, melted together in several furnaces.
  v12::Hotbar h{};h[0]="stone_pickaxe";
  v12::Stock s{{"oak_log",16},{"cooked_beef",8},{"stone_pickaxe",1},{"crafting_table",1}};
  auto step=v21::next(s,h,"nether_prep",1);assert(step.action=="mine"&&step.item=="iron_ore"&&step.count==36);
  s["raw_iron"]=36;step=v21::next(s,h,"nether_prep",1);assert(step.action=="mine"&&step.item=="coal_ore");
  s["coal"]=9;step=v21::next(s,h,"nether_prep",1);assert(step.action=="mine"&&step.item=="stone");
  s["cobblestone"]=40;step=v21::next(s,h,"nether_prep",1);assert(step.action=="craft"&&step.item=="furnace"&&step.count==4);
  s["furnace"]=4;step=v21::next(s,h,"nether_prep",1);assert(step.action=="smelt"&&step.item=="iron_ingot"&&step.count==36);
  s.erase("raw_iron");s["iron_ingot"]=36;s["stick"]=8;step=v21::next(s,h,"nether_prep",1);assert(step.action=="craft"&&step.item=="iron_pickaxe");
  assert(v12::furnacesFor(4)==1&&v12::furnacesFor(8)==2&&v12::furnacesFor(16)==3&&v12::furnacesFor(64)==4);
  // Straw instead of a hunt.
  assert(v21::next({{"hay_block",2}},{},"food",4).item=="wheat"&&v21::next({{"wheat",9},{"crafting_table",1}},{},"food",4).item=="bread");
 }
 { // Making room: junk first, then spare stone, then raw meat, and nothing the player brought along.
  using namespace inventorypressure;
  v13::Snapshot bag;bag.size=36;
  bag.slots[0]={"mutton",12};bag.slots[1]={"cobblestone",64};bag.slots[2]={"leather",3};bag.slots[3]={"iron_pickaxe",1};
  bag.stock={{"mutton",12},{"cobblestone",64},{"leather",3},{"iron_pickaxe",1}};
  const v12::Stock nothing,leather{{"leather",3}},all{{"leather",3},{"mutton",12}};
  assert(choose(bag,"coal",0,0,&nothing)->item=="leather");
  assert(choose(bag,"coal",0,0,&leather)->item=="cobblestone");
  assert(choose(bag,"coal",0,0)->item=="cobblestone");
  assert(choose(bag,"coal",0,64,&leather)->item=="mutton");
  assert(!choose(bag,"mutton",0,64,&leather));
  assert(!choose(bag,"coal",0,64,&all));
  assert(choose(bag,"coal",0,64,&all,Last::Junk)->item=="leather"); // Rather than stand still.
  v12::Stock needed=nothing;needed["leather"]=kNeeded;
  assert(choose(bag,"coal",0,64,&needed,Last::Junk)->item=="mutton");
  bag.slots[20]={"granite",9};bag.stock["granite"]=9;
  const v12::Stock granite{{"granite",9}};
  assert(stored(bag,"coal",0,64,&granite)->item=="granite"&&freeSlots(bag)==31); // Rubbish goes in any case.
  {auto spareSet=bag;spareSet.slots[2]={"shield",1};spareSet.stock["shield"]=2; // A second one is no loss, the only one is.
   assert(twice(spareSet.stock,"shield")&&!twice(spareSet.stock,"iron_sword"));
   assert(spare(spareSet.stock,"shield",1,0,0,&nothing,Last::Junk)&&!spare(spareSet.stock,"shield",1,0,0,&nothing));}
  {auto twice=bag;twice.slots[1]={"granite",9};twice.stock["granite"]=18; // The hotbar has some: nothing to bring.
   assert(!stored(twice,"coal",0,64,&granite)||stored(twice,"coal",0,64,&granite)->item!="granite");}
  assert(!outclassed(bag.stock,"iron_pickaxe")&&outclassed(bag.stock,"stone_pickaxe")&&!outclassed(bag.stock,"stone_axe"));
  for(const auto item:{"diamond","obsidian","ender_pearl","blaze_rod","bucket","water_bucket","cooked_beef","shield","torch","string","feather","flint","golden_boots"})
   assert(!junk(item)&&!expendable(item));
 }
 {
  const auto leftovers=v22::expectedLeftovers("raw_iron","iron_ingot");
  assert(leftovers[0]=="raw_iron"&&leftovers[1]=="coal"&&leftovers[2]=="iron_ingot");
  assert(std::string_view(v22::furnaceSlots[2])=="furnace_output_items");
  v22::TransferSource source;
  source.start(0);assert(std::string_view(source.collection())=="hotbar_items");
  assert(source.tryOther()&&std::string_view(source.collection())=="inventory_items");
  assert(!source.tryOther());
  source.start(17);assert(std::string_view(source.collection())=="inventory_items");
  assert(source.tryOther()&&std::string_view(source.collection())=="hotbar_items");
  int sent=0;while(auto request=v22::fuelRequest(17,sent)){assert(request==1);sent+=request;}
  assert(sent==3);
  assert(v22::fuelFor(0)==0&&v22::fuelFor(64)==8);
  assert(v22::fuelFor(std::numeric_limits<int>::max())==268435456);
 }
 {
  Pickup pickup;int inventoryReads=0,looks=0;
  for(int tick=0;tick<50;++tick){inventoryReads+=pickup.inventoryDue();looks+=pickup.lookDue();}
  assert(inventoryReads==10&&looks==10);
  // Beside it or up to two blocks lower, never from a block above.
  assert(Pickup::within({.5f,64,.5f},{1.7f,64,1.7f})&&!Pickup::within({.5f,64,.5f},{2.f,64,.5f}));
  assert(Pickup::within({.5f,64,.5f},{.5f,66,.5f})&&!Pickup::within({.5f,64,.5f},{.5f,63,.5f}));
  assert(leastYield("diamond")==1&&leastYield("redstone")==4&&leastYield("raw_copper")==2);
  v12::Hotbar slots{};slots[0]="wooden_pickaxe";
  assert(!v12::equipped(slots,"iron_sword"));slots[1]="diamond_sword";
  assert(v12::equipped(slots,"iron_sword"));assert(!v12::equipped(slots,"iron_pickaxe"));
  v12::Stock ready{{"oak_log",16},{"diamond_pickaxe",1},{"iron_sword",1},{"shield",1},
   {"iron_helmet",1},{"iron_chestplate",1},{"iron_leggings",1},{"iron_boots",1},
   {"bucket",1},{"flint_and_steel",1},{"golden_boots",1},{"cobblestone",64},{"cooked_beef",v21::netherFoodLow}};
  assert(v21::next(ready,{},"nether_prep",1).action=="have"); // No coal or torch reserve required.
  // Never into the Nether with little food, not even where animals are rare.
  auto hungry=ready;hungry["cooked_beef"]=v21::netherFoodLow-1;
  assert(v21::next(hungry,{},"nether_prep",1).item=="raw_food"&&v21::next(hungry,{},"nether_prep",1,0,false,false,true).action=="have");
  hungry["cooked_beef"]=v21::netherFoodLeast-1;assert(v21::next(hungry,{},"nether_prep",1,0,false,false,true).item=="raw_food");
  // One diamond pickaxe opens the way; the diamonds for the spares come along with the first.
  auto pick=ready;pick.erase("diamond_pickaxe");pick["iron_pickaxe"]=1;pick["stick"]=8;pick["crafting_table"]=1;
  v12::Hotbar held{};held[0]="iron_pickaxe";
  assert(v21::next(pick,held,"nether_prep",1).item=="diamond_ore"&&v21::next(pick,held,"nether_prep",1).count==9);
  pick["diamond"]=3;pick["diamond_pickaxe"]=1;assert(v21::next(pick,held,"nether_prep",1).item=="diamond_pickaxe");
  // In the middle of the hunt for rods it does not turn back as long as there is a meal left.
  auto rods=ready;rods["cooked_beef"]=2;rods["blaze_rod"]=3;assert(v21::next(rods,{},"end_prep",1,1).item=="blaze_rod");
  rods["cooked_beef"]=1;assert(v21::next(rods,{},"end_prep",1,1).item!="blaze_rod");
  for(const auto* item:{"raw_iron","diamond","raw_gold","raw_copper","coal","flint","wood_log","obsidian","ancient_debris","cobblestone"})
      assert(v12::miningDrop(v12::mineBlock(item))==item);
  assert(v12::miningDrop("minecraft:deepslate_diamond_ore")=="diamond");
  assert(v12::miningDrop("spruce_log")=="spruce_log");
  assert(v12::miningDrop("air").empty());
  assert(v12::requirement("stripped_birch_wood").kind=="axe");
 }

 {
  // Device regression: oak preview first, three oak planks owned, thirteen
  // birch logs. Existing planks must not choose the oak-log recipe.
  v12::Stock stock{{"oak_planks",3},{"birch_log",13}};
  assert(v12::craftRecipeItem("wood_planks",stock)=="birch_planks");
  assert(v12::craftRecipeItem("crafting_table",stock)=="crafting_table");
  stock={{"stripped_dark_oak_wood",2}};assert(v12::plankRecipeFor(stock)=="dark_oak_planks");
  stock={{"crimson_hyphae",1}};assert(v12::plankRecipeFor(stock)=="crimson_planks");
  stock={{"oak_log",0},{"warped_stem",2}};assert(v12::plankRecipeFor(stock)=="warped_planks");
  stock={{"log2",13},{"oak_planks",3}};assert(v12::plankRecipeFor(stock).empty());
  assert(v12::woodLog("stripped_birch_wood")&&v12::woodLog("warped_hyphae"));
 }

 {
  v12::Hotbar hotbar{};v12::Stock stock{{"diamond_sword",1},{"diamond_helmet",1}};
  assert(v21::satisfied(stock,hotbar,"iron_sword",1));
  assert(v21::satisfied(stock,hotbar,"iron_helmet",1));
  assert(!v21::satisfied(stock,hotbar,"golden_boots",1));
  auto resource=v21::next(stock,hotbar,"hunt_ender_pearl",16);
  assert(resource.action=="hunt"&&resource.item=="ender_pearl"&&resource.count==16);
  stock["ender_pearl"]=16;assert(v21::next(stock,hotbar,"hunt_ender_pearl",16).action=="have");
  stock["blaze_powder"]=16;stock["ender_pearl"]=0;
  resource=v12::next(stock,hotbar,"ender_eye",16);assert(resource.action=="hunt"&&resource.item=="ender_pearl");
  stock["ender_pearl"]=16;resource=v12::next(stock,hotbar,"ender_eye",16);assert(resource.action=="craft");
  stock.clear();stock["iron_sword"]=1;
  resource=v12::next(stock,hotbar,"blaze_rod",8);assert(resource.action=="hunt"&&resource.item=="blaze_rod");
  resource=v12::next(stock,hotbar,"string",3);assert(resource.action=="hunt");
  assert(huntTarget("blaze_rod").hostile&&!huntTarget("blaze_rod").surface);
  assert(huntTarget("feather").types==std::vector<int>{4874});
  assert(huntTarget("netherite_upgrade_smithing_template").types.empty());
 }

 SupplySession session;session.start("nether_prep",1,256);session.progress(255);
 for(int i=0;i<10;++i)assert(!session.retry());
 assert(session.retry()&&session.goal=="nether_prep");
 session.paused=true;assert(!session.retry());session.progress(254);assert(!session.paused);
 for(int i=0;i<100;++i)session.retry();assert(session.paused&&session.goal=="nether_prep");
 session.clear();assert(session.goal.empty()&&!session.retry());
 session.start("end_prep",1,200);session.paused=true;session.waitingItem="wooden_pickaxe";session.waitingBaseline=0;
 assert(!session.observeWaiting(0)&&session.paused);
 assert(session.observeWaiting(1)&&!session.paused&&session.goal=="end_prep"&&session.steps==200);
 assert(!session.observeWaiting(2));
 session.clear();assert(!session.observeWaiting(1));
 session.start("end_prep",1,200);session.waitingItem="iron_ingot";session.waitingBaseline=2;
 for(int i=0;i<1000;++i){if(session.pollDue())assert(!session.observeWaiting(2));}
 assert(!session.paused&&session.retries==0);assert(session.observeWaiting(3));
 assert(session.beginAttempt()&&session.retries==1);
 session.clear();assert(!session.pollDue()&&!session.beginAttempt());
 // A drop that fell out of reach is mined again, but not forever.
 session.start("stone_pickaxe",1,200);
 for(int loss=1;loss<=3;++loss){
  session.awaitDrop("cobblestone",0,200-loss);int polls=1;
  while(!session.dropLost()){assert(!session.observeWaiting(0));++polls;}
  assert(polls==4&&session.waitingItem.empty()&&session.paused==(loss==3)&&session.steps==200-loss);
 }
 session.awaitDrop("cobblestone",0,190);assert(session.observeWaiting(1)&&session.lost==0&&!session.dropLost());
 session.clear();

 assert(v12::requirement("furnace").kind=="pickaxe"&&v12::requirement("furnace").minimum==1);
 assert(v12::requirement("crafting_table").minimum==0);
 v12::Hotbar h{};v12::Stock s;
 // A replacement in the main inventory is equipped before attempting the ore.
 s["iron_pickaxe"]=1;
 auto replacement=v12::next(s,h,"diamond",1);
 assert(replacement.action=="equip"&&replacement.item=="iron_pickaxe");
 s.clear();s["stone_pickaxe"]=1;s["raw_iron"]=3;s["furnace"]=1;s["coal"]=1;
 replacement=v12::next(s,h,"iron_pickaxe",1);
 assert(replacement.action!="have");
 s.clear();
 auto reserve=v21::next(s,h,"nether_prep",1);
 assert(reserve.action=="mine"&&reserve.item=="wood_log"&&reserve.count==16);
 s["spruce_log"]=1;s["birch_planks"]=3;
 reserve=v21::next(s,h,"nether_prep",1);
 assert(reserve.action=="mine"&&reserve.item=="wood_log"&&reserve.count==15);
 s.clear();s["oak_log"]=16;
 reserve=v21::next(s,h,"nether_prep",1);
 assert(reserve.action=="craft"&&reserve.item=="wood_planks");
 s.clear();
 s["cooked_beef"]=8;s["cooked_porkchop"]=8;
 assert(v21::next(s,h,"food",16).action=="have");
 s.clear();s["iron_sword"]=1;
 auto need=v21::next(s,h,"food",16);
 assert(need.action=="hunt"&&need.count==16&&need.item=="raw_food");
 const v12::Stock early{{"wooden_sword",1},{"oak_planks",8}};
 assert(v21::next(early,h,"food",16).action=="hunt");
 assert(v21::next(early,h,"nether_prep",1).item=="raw_food");
 assert(v12::next(early,h,"feather",4).action=="hunt");
 assert(v21::next(early,h,"hunt_feather",4).action=="hunt");
 assert(v21::next(early,h,"hunt_ender_pearl",4).action!="hunt");
 s["beef"]=7;s["furnace"]=1;s["coal"]=1;
 need=v21::next(s,h,"food",16);
 assert(need.action=="smelt"&&need.item=="cooked_beef"&&need.count==7);
 s.erase("iron_sword");
 assert(v21::next(s,h,"food",16).action=="smelt");
 s.clear();s["iron_pickaxe"]=1;s["oak_log"]=4;s["cooked_beef"]=15;
 assert(v21::next(s,h,"nether_prep",1).action!="hunt");
 assert(v21::next(s,h,"food",16).action!="have");
 for(auto id:{"cooked_beef","cooked_porkchop","cooked_mutton","cooked_chicken"})assert(!v22::ingredient(id).empty());
 s.clear();s["diamond_pickaxe"]=1;s["netherite_ingot"]=1;s["smithing_table"]=1;
 need=v21::next(s,h,"netherite_prep",1);
 assert(need.action=="obtain"&&need.item=="netherite_upgrade_smithing_template");
 s["netherite_upgrade_smithing_template"]=1;
 assert(v21::next(s,h,"netherite_prep",1).action=="have");
 s.clear();s["blaze_rod"]=8;
 need=v12::next(s,h,"blaze_powder",16);
 assert(need.action=="craft"&&need.count==16);
 s.clear();s["ancient_debris"]=4;s["furnace"]=1;s["coal"]=1;
 need=v12::next(s,h,"netherite_scrap",4);
 assert(need.action=="smelt"&&need.count==4);
 assert(v22::ingredient("netherite_scrap")=="ancient_debris");
 s.clear();s["diamond_pickaxe"]=1;s["torch"]=16;
 for(auto id:{"iron_sword","shield","iron_helmet","iron_chestplate","iron_leggings","iron_boots","bucket","flint_and_steel","golden_boots"})s[id]=1;
 s["cobblestone"]=128;s["cooked_mutton"]=v21::netherFoodLow;s["oak_planks"]=8;
 assert(v21::next(s,h,"nether_prep",1).action=="have");
 s["diamond_sword"]=1;s["ender_eye"]=20;s["bow"]=1;s["arrow"]=64;
 assert(v21::next(s,h,"end_prep",1).action=="have");
 auto dimensional=s;dimensional.erase("ender_eye");
 auto stage=v21::next(dimensional,h,"end_prep",1,0);assert(stage.action=="portal"&&stage.item=="nether");
 auto frameReady=dimensional;frameReady.erase("diamond_pickaxe");frameReady["iron_pickaxe"]=1;
 frameReady.erase("cobblestone");frameReady["cobbled_deepslate"]=64;
 const auto reuseFrame=v21::next(frameReady,h,"end_prep",1,0,false,true);
 assert(reuseFrame.action=="portal"&&reuseFrame.item=="nether");
 assert(v21::next(frameReady,h,"end_prep",1,0).action!="portal");
 stage=v21::next(dimensional,h,"end_prep",1,1);assert(stage.action=="hunt"&&stage.item=="blaze_rod");
 dimensional["blaze_rod"]=10;stage=v21::next(dimensional,h,"end_prep",1,1);assert(stage.action=="hunt"&&stage.item=="ender_pearl");
 const auto fallback=v21::next(dimensional,h,"end_prep",1,1,true);
 assert(fallback.action=="portal"&&fallback.item=="overworld");
 auto stillRods=dimensional;stillRods["blaze_rod"]=7;
 assert(v21::next(stillRods,h,"end_prep",1,1,true).item=="blaze_rod");
 dimensional["ender_pearl"]=20;stage=v21::next(dimensional,h,"end_prep",1,1);assert(stage.action=="portal"&&stage.item=="overworld");
 { // Pearls are missing: by day the rest of the outfit comes first, and pearls once that is complete.
  auto noPearls=s;noPearls.erase("ender_eye");noPearls.erase("ender_pearl");noPearls["blaze_powder"]=20;
  const auto at=[&](bool day){return v21::next(noPearls,h,"end_prep",1,0,false,false,false,false,day);};
  assert(at(false).item=="ender_pearl"&&at(true).item=="ender_pearl");
  noPearls.erase("bow");assert(at(false).item=="ender_pearl"&&at(true).item!="ender_pearl");
 }
 stage=v21::next(s,h,"end_prep",1,2);assert(stage.action=="unsupported");
 stage=v21::next(s,h,"end_prep",1,-1);assert(stage.action=="unsupported");
 // A complete End kit does not need gold boots, a bucket, or a diamond tool.
 v12::Stock lean{{"iron_sword",1},{"shield",1},{"iron_helmet",1},{"iron_chestplate",1},{"iron_leggings",1},{"iron_boots",1},
  {"ender_eye",20},{"bow",1},{"arrow",64},{"cooked_beef",16},{"cobbled_deepslate",96},{"cobblestone",32}};
 assert(v21::next(lean,{},"end_prep",1).action=="have");
 // Replay partial inventory checkpoints: three rods buy exactly six new eyes.
 // No portal or duplicate batch is allowed after verified resource gains.
 auto replay=lean;
 replay["ender_eye"]=10;replay["ender_pearl"]=6;replay["blaze_rod"]=3;
 auto replayStep=v21::next(replay,h,"end_prep",1,0);
 assert(replayStep.action=="craft"&&replayStep.item=="blaze_powder"&&replayStep.count==6);
 replay.erase("blaze_rod");replay["blaze_powder"]=6;
 replayStep=v21::next(replay,h,"end_prep",1,0);
 assert(replayStep.action=="craft"&&replayStep.item=="ender_eye"&&replayStep.count==6);
 replay.erase("blaze_powder");replay.erase("ender_pearl");replay["ender_eye"]=20;
 assert(v21::next(replay,h,"end_prep",1,0).action=="have");
 assert(!v21::preferGoldBoots("end_prep",0,lean));
 assert(v21::preferGoldBoots("end_prep",1,lean));
 assert(v21::preferGoldBoots("end_prep",0,dimensional)==false); // Rods are owned here.
 auto missingRodKit=dimensional;missingRodKit.erase("blaze_rod");
 assert(v21::preferGoldBoots("end_prep",0,missingRodKit));
 assert(v13::preferArmorForRoute("iron_boots","golden_boots",false));
 assert(!v13::preferArmorForRoute("iron_boots","golden_boots",true));
 assert(v21::relevantEndPrepTool({"hunt","ender_pearl",2,""},"sword"));
 assert(!v21::relevantEndPrepTool({"hunt","ender_pearl",2,""},"pickaxe"));
 assert(v21::relevantEndPrepTool({"mine","stone",16,""},"pickaxe"));
 assert(!v21::relevantEndPrepTool({"have","end_prep",1,""},"axe"));
 auto readyPowder=lean;readyPowder["ender_eye"]=8;readyPowder["blaze_rod"]=2;
 readyPowder["blaze_powder"]=4;readyPowder["ender_pearl"]=8;
 auto powderCraft=v21::next(readyPowder,{},"end_prep",1,0);
 assert(powderCraft.action=="craft"&&powderCraft.item=="blaze_powder"&&powderCraft.count==4);
 readyPowder["ender_pearl"]=0;
 auto localPearls=v21::next(readyPowder,{},"end_prep",1,0);
 assert(localPearls.action=="hunt"&&localPearls.item=="ender_pearl"&&localPearls.count==8);
 readyPowder["cooked_beef"]=0;
 assert(v21::next(readyPowder,{},"end_prep",1,0).item=="raw_food");
 auto noStringSafety=lean;noStringSafety.erase("bow");noStringSafety.erase("cooked_beef");noStringSafety["stick"]=3;
 assert(v21::next(noStringSafety,{},"end_prep",1,0).item=="raw_food");
 v12::Stock netherFood{{"beef",16},{"coal",1}};
 assert(v21::next(netherFood,{},"food",16,1).item=="overworld");
 netherFood["furnace"]=1;
 auto batch=v21::next(netherFood,{},"food",16,1);
 assert(batch.action=="smelt"&&batch.item=="cooked_beef"&&batch.count==8);
 netherFood["coal"]=0;
 assert(v21::next(netherFood,{},"food",16,1).item=="overworld");
 readyPowder["ender_pearl"]=8;readyPowder["cooked_beef"]=0;readyPowder.erase("iron_sword");
 auto secureReturn=v21::next(readyPowder,{},"end_prep",1,1);
 assert(secureReturn.action=="portal"&&secureReturn.item=="overworld");
 s["cooked_mutton"]=15;
 assert(v21::next(s,h,"end_prep",1).action=="hunt");
 s["cooked_mutton"]=3;
 assert(v21::next(s,h,"end_prep",1).action=="hunt");
}
