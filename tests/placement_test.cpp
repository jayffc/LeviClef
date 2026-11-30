#include "bot/PlacementProgress.hpp"
#include "bot/JumpClearance.hpp"
#include "bot/StationPlacement.hpp"
#include "bot/InventoryProbe.hpp"
#include "world_fixture.hpp"
#include <iostream>
#include <stdexcept>
using namespace levibatone::bot;
using Action=PlacementProgress::Action;
#define CHECK(c) do{if(!(c))throw std::runtime_error(std::string(#c)+" at line "+std::to_string(__LINE__));}while(false)
void progressTests(){
 PlacementProgress progress;PlacementProgress::Observation o;
 for(int i=0;i<4;++i)CHECK(progress.tick(o)==Action::Wait);
 CHECK(progress.tick(o)==Action::Aim);o.aligned=true;CHECK(progress.tick(o)==Action::Press);
 CHECK(progress.tick(o)==Action::Wait);CHECK(progress.tick(o)==Action::Release);
 // The old timeout was only 20 ticks. A delayed world update is still accepted.
 for(int i=0;i<40;++i)CHECK(progress.tick(o)==Action::Wait);
 o.placed=true;CHECK(progress.tick(o)==Action::Complete);
 progress.reset();o={};o.hazard=true;CHECK(progress.tick(o)==Action::Failed);
 progress.reset();o={};o.targetEmpty=false;CHECK(progress.tick(o)==Action::Failed);
 progress.reset();o={};o.supportSafe=false;CHECK(progress.tick(o)==Action::Failed);
 progress.reset();o={};for(int i=0;i<5;++i)progress.tick(o);o.aligned=true;CHECK(progress.tick(o)==Action::Press);
 int press=0,release=0;bool failed=false;
 for(int i=0;i<100;++i){auto action=progress.tick(o);press+=action==Action::Press;release+=action==Action::Release;if(action==Action::Failed){failed=true;break;}}
 CHECK(failed&&press==0&&release==1&&progress.reason()=="placement not observed after use");
}
void terrainTests(){
 auto& world=World::get();BlockPos feet{0,0,0};testworld::reset();
 auto flat=station::placements(world,feet,{});CHECK(!flat.empty());
 auto first=flat.front().target;auto alternative=station::placements(world,feet,{first});
 CHECK(!alternative.empty()&&alternative.front().target!=first);
 testworld::put({1,0,0},"stone");auto step=station::placements(world,feet,{});
 CHECK(std::any_of(step.begin(),step.end(),[](const PlaceTask& p){return p.target==BlockPos{1,1,0};}));
 testworld::reset();
 for(int x=-2;x<=2;++x)for(int z=-2;z<=2;++z)if(x||z)for(int y=-3;y<0;++y)testworld::put({x,y,z},"air");
 auto edge=station::placements(world,feet,{});CHECK(!edge.empty());
 CHECK(std::all_of(edge.begin(),edge.end(),[](const PlaceTask& p){return std::abs(p.target.x)>2||std::abs(p.target.z)>2;}));
 testworld::reset();testworld::put({1,-1,0},"air");testworld::put({1,-2,0},"air");
 auto depression=station::placements(world,feet,{});
 CHECK(std::any_of(depression.begin(),depression.end(),[](const PlaceTask& p){return p.target==BlockPos{1,-2,0};}));
 testworld::reset();testworld::put({2,0,0},"lava");CHECK(!station::safeTarget(world,{1,0,0},feet));
 testworld::reset();testworld::put({1,0,0},"snow_layer");CHECK(!station::safeTarget(world,{1,0,0},feet));
 CHECK(!station::safeTarget(world,feet,feet));CHECK(!station::safeTarget(world,{32,0,0},feet));
 testworld::reset();Goal goal;goal.type=Goal::Type::Block;goal.x=2;goal.y=0;goal.z=0;
 Pathfinder::Budget budget;budget.maxNodes=256;budget.timeoutMs=budget.failureTimeoutMs=100;
 auto path=Pathfinder::calculate(feet,goal,budget);CHECK(path&&station::walkingOnly(*path));
 Path unsafe=*path;unsafe.edges.front().toBreak.push_back({1,0,0});CHECK(!station::walkingOnly(unsafe));
 unsafe=*path;unsafe.edges.front().toPlace.push_back({{1,0,0},{1,-1,0},1});CHECK(!station::walkingOnly(unsafe));
 budget.avoidEdges.push_back({{1,0,0},{2,0,0}});path=Pathfinder::calculate(feet,goal,budget);CHECK(path&&path->complete);
 auto previous=feet;for(const auto& e:path->edges){CHECK(!(previous==BlockPos{1,0,0}&&e.dest==BlockPos{2,0,0}));previous=e.dest;}
}
void jumpTests(){
 testworld::reset();auto& world=World::get();
 CHECK(jumpHeadroom(world,{.5f,0,.5f}));
 testworld::put({0,2,0},"stone");CHECK(!jumpHeadroom(world,{.5f,0,.5f}));
 testworld::reset();testworld::put({1,2,0},"stone");
 CHECK(jumpHeadroom(world,{.5f,0,.5f}));
 CHECK(!jumpHeadroom(world,{.8f,0,.5f}));
}
void hotbarTests(){
 CHECK(v13::armorItem("iron_chestplate")&&!v13::armorItem("iron_pickaxe"));
 CHECK(v13::preferArmor("diamond_helmet","iron_helmet","nether_prep"));
 CHECK(v13::preferArmor("golden_boots","iron_boots","nether_prep"));
 CHECK(!v13::preferArmor("iron_boots","golden_boots","nether_prep"));
 CHECK(!v13::preferArmor("iron_helmet","diamond_helmet","nether_prep"));

 v13::Snapshot inventory;inventory.size=36;
 for(int i=0;i<9;++i)inventory.slots[i]={"iron_pickaxe",1};inventory.slots[8]={"dirt",32};inventory.slots[9]={"furnace",1};
 CHECK(!v13::hotbarRoom(inventory)&&v13::inventoryRoom(inventory));CHECK(v13::hotbarSpare(inventory)=="dirt");
 inventory.slots[0]={"wooden_pickaxe",1};CHECK(v13::hotbarSpare(inventory)=="wooden_pickaxe");
 CHECK(v13::conserved({{"furnace",1}},{{"furnace",1},{"coal",2}}));CHECK(!v13::conserved({{"furnace",1}},{}));
}
int main(){try{progressTests();terrainTests();jumpTests();hotbarTests();std::cout<<"placement/terrain/path/hotbar: passed\n";}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
