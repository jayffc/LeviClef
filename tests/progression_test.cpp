#include "bot/Progress21.hpp"
#include "bot/SupplySession.hpp"
#include "bot/Smelt22.hpp"
#include <cassert>
using namespace levibatone::bot;
int main(){
 SupplySession session;session.start("nether_prep",1,256);session.progress(255);
 for(int i=0;i<10;++i)assert(!session.retry());
 assert(session.retry()&&session.goal=="nether_prep");
 session.paused=true;assert(!session.retry());session.progress(254);assert(!session.paused);
 for(int i=0;i<100;++i)session.retry();assert(session.paused&&session.goal=="nether_prep");
 session.clear();assert(session.goal.empty()&&!session.retry());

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
 s["beef"]=7;s["furnace"]=1;s["coal"]=1;
 need=v21::next(s,h,"food",16);
 assert(need.action=="smelt"&&need.item=="cooked_beef"&&need.count==7);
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
 s["cobblestone"]=128;s["cooked_mutton"]=16;s["oak_planks"]=8;
 assert(v21::next(s,h,"nether_prep",1).action=="have");
 s["diamond_sword"]=1;s["ender_eye"]=16;s["bow"]=1;s["arrow"]=64;
 assert(v21::next(s,h,"end_prep",1).action=="have");
 s["cooked_mutton"]=15;
 assert(v21::next(s,h,"end_prep",1).action=="hunt");
}
