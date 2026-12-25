#include "bot/PlacementProgress.hpp"
#include "bot/JumpClearance.hpp"
#include "bot/ReturnRoute.hpp"
#include "bot/FoodSearch.hpp"
#include "bot/EndPortal.hpp"
#include "bot/NetherPortal.hpp"
#include "bot/UseSafety.hpp"
#include "bot/FarmReplant.hpp"
#include "bot/StationPlacement.hpp"
#include "bot/BuildApproach.hpp"
#include <limits>
#include <deque>
#include "bot/RoutePlanner.hpp"
#include "bot/Tower.hpp"
#include "bot/DigCost.hpp"
#include "bot/LiquidEscape.hpp"
#include "bot/OreDepth.hpp"
#include "bot/InventoryProbe.hpp"
#include "world_fixture.hpp"
#include <iostream>
#include <stdexcept>
using namespace levibatone::bot;
using Action=PlacementProgress::Action;
#define CHECK(c) do{if(!(c))throw std::runtime_error(std::string(#c)+" at line "+std::to_string(__LINE__));}while(false)
void progressTests(){
 v13::Snapshot bag;
 bag.slots[8]={"crafting_table",1};
 for(int slot : {-1,0,9,36}){bag.selectedSlot=slot;CHECK(!v13::holding(bag,"crafting_table"));}
 bag.selectedSlot=8;CHECK(v13::holding(bag,"crafting_table"));CHECK(!v13::holding(bag,"furnace"));
 bag.slots[8].count=0;CHECK(!v13::holding(bag,"crafting_table"));

 PlacementProgress progress;PlacementProgress::Observation o;
 o.placed=true;CHECK(progress.tick(o)==Action::Complete&&!progress.requested());
 progress.reset();o={};
 for(int i=0;i<4;++i)CHECK(progress.tick(o)==Action::Wait);
 CHECK(progress.tick(o)==Action::Aim);o.aligned=true;CHECK(progress.tick(o)==Action::Press);
 CHECK(progress.tick(o)==Action::Wait);CHECK(progress.tick(o)==Action::Release);
 // The old timeout was only 20 ticks. A delayed world update is still accepted.
 for(int i=0;i<40;++i)CHECK(progress.tick(o)==Action::Wait);
 o.placed=true;CHECK(progress.tick(o)==Action::Complete&&progress.requested());
 progress.reset();o={};o.hazard=true;CHECK(progress.tick(o)==Action::Failed);
 progress.reset();o={};o.targetEmpty=false;CHECK(progress.tick(o)==Action::Failed);
 progress.reset();o={};o.supportSafe=false;CHECK(progress.tick(o)==Action::Failed);
 progress.reset();o={};for(int i=0;i<5;++i)progress.tick(o);o.aligned=true;CHECK(progress.tick(o)==Action::Press);
 int press=0,release=0;bool failed=false;
 for(int i=0;i<100;++i){auto action=progress.tick(o);press+=action==Action::Press;release+=action==Action::Release;if(action==Action::Failed){failed=true;break;}}
 CHECK(failed&&press==0&&release==1&&progress.reason()=="placement not observed after use");
}
void looseTests(){
 // Sand above a block comes down, and nothing worse may follow it.
 testworld::reset();auto& w=World::get();
 const BlockPos p{2,0,0};testworld::put(p,"stone");
 CHECK(terrain14::looseAbove(w,p)==0&&terrain14::diggable(w,p));
 testworld::put({2,1,0},"sand");testworld::put({2,2,0},"gravel");
 CHECK(terrain14::looseAbove(w,p)==2&&terrain14::diggable(w,p));
 testworld::put({3,2,0},"water");CHECK(terrain14::looseAbove(w,p)==-1&&!terrain14::diggable(w,p));
 testworld::put({3,2,0},"stone");testworld::put({2,3,0},"lava");CHECK(terrain14::looseAbove(w,p)==-1);
 for(int y=1;y<=5;++y)testworld::put({2,y,0},"sand");CHECK(terrain14::looseAbove(w,p)==5);
 testworld::put({2,6,0},"sand");CHECK(terrain14::looseAbove(w,p)==-1); // A dune, not a pocket.

 // Shut in: the way out leads below sand, but never takes it down on the own head.
 testworld::reset();
 for(int x=-3;x<=3;++x)for(int z=-3;z<=3;++z)for(int y=0;y<4;++y)if(x||z||y>1)testworld::put({x,y,z},y==2?"stone":"sand");
 Pathfinder::Budget dig;dig.digTerrain=true;dig.maxNodes=4000;
 const auto out=Pathfinder::calculate({0,0,0},{Goal::Type::Block,6,0,0},dig);CHECK(out&&out->complete);
 BlockPos from=out->start;
 for(const auto& edge:out->edges){
  for(const auto& b:edge.toBreak)CHECK(!(b.x==from.x&&b.z==from.z&&b.y>from.y&&terrain14::looseAbove(w,b)));
  from=edge.dest;
 }
 // Each block that comes down costs another dig.
 const auto cost=[&](const char* above){
  testworld::reset();
  for(int y=0;y<6;++y)for(int z=-1;z<=1;++z)if(z)for(int x=-1;x<=3;++x)testworld::put({x,y,z},"bedrock");
  for(int y=0;y<6;++y){testworld::put({-1,y,0},"bedrock");testworld::put({1,y,0},y<2?"dirt":y==2?above:"stone");}
  testworld::put({0,2,0},"bedrock");
  return Pathfinder::calculate({0,0,0},{Goal::Type::Block,3,0,0},dig)->cost;
 };
 CHECK(cost("gravel")>cost("stone")+20);
}
void terrainTests(){
 CHECK(!World::nameMatches("minecraft:crying_obsidian","obsidian"));
 CHECK(World::nameMatches("minecraft:obsidian","obsidian"));
 CHECK(World::nameMatches("minecraft:lit_furnace","furnace"));
 CHECK(!World::nameMatches("minecraft:blast_furnace","furnace"));
 for(auto name:{"stripped_birch_wood","warped_hyphae","oak_log","crimson_stem"}){
  CHECK(v12::woodLog(name)&&World::nameMatches(std::string("minecraft:")+name,"wood_log"));
 }

 for(auto name:{"melon_stem","attached_pumpkin_stem","mushroom_stem"}){
  CHECK(!v12::woodLog(name));CHECK(!World::nameMatches(name,"wood_log"));
 }
 CHECK(World::nameMatches("minecraft:stripped_warped_stem","wood_log"));
 // Struck redstone ore glows under another identifier.
 for(auto id:{"lit_redstone_ore","lit_deepslate_redstone_ore","deepslate_redstone_ore"}){
  CHECK(World::nameMatches(id,v12::miningTarget("redstone")));CHECK(v12::requirement(id).minimum==3);
 }
 CHECK(!World::nameMatches("redstone_wire",v12::miningTarget("redstone")));
 CHECK(v12::miningDrop(v12::miningTarget("lapis"))=="lapis_lazuli");
 CHECK(v12::requirement("orange_terracotta").kind=="pickaxe"&&v12::requirement("soul_sand").kind=="shovel");
 CHECK(!World::nameMatches("minecraft:stripped_spruce_log","spruce_log"));
 for(auto item:{"diamond","raw_iron","raw_copper","raw_gold"}){
  auto target=v12::miningTarget(std::string("minecraft:")+item);
  CHECK(World::nameMatches("minecraft:deepslate_"+target,target));
  CHECK(!World::nameMatches(std::string("minecraft:")+item+"_block",target));
  CHECK(v12::miningDrop(target)==item);
 }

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
void returnTests(){
 ReturnRoute route;int overworld=1,nether=2;
 route.record({0,0,0},&overworld,true);
 route.record({3,-2,0},&overworld,false);route.record({6,-4,0},&overworld,false);
 CHECK(route.size()==3);
 auto point=route.retreat({6,-4,0});CHECK(point&&*point==BlockPos({3,-2,0}));
 route.record({8,-4,0},&overworld,false);CHECK(route.size()==3);
 point=route.retreat({3,-2,0});CHECK(point&&*point==BlockPos({0,0,0}));
 CHECK(!route.retreat({0,0,0}));CHECK(!route.retreat({4,3,0}));
 route.finish();route.abandon();CHECK(!route.retreat({6,-4,0}));
 route.record({0,0,0},&nether,false);CHECK(route.size()==1);
 route.clear();CHECK(!route.retreat({0,0,0}));
 for(int i=0;i<1000;++i)route.record({i*3,0,0},&overworld,false);
 CHECK(route.size()==512);
 ReturnRoute blocked;
 blocked.record({0,0,0},&overworld,true);
 blocked.record({3,-2,0},&overworld,false);
 blocked.record({6,-4,0},&overworld,false);
 auto waypoint=blocked.retreat({6,-4,0});CHECK(waypoint && *waypoint==BlockPos({3,-2,0}));
 blocked.skipBlocked({99,0,0});CHECK(blocked.retreat({6,-4,0})==waypoint);
 blocked.skipBlocked(*waypoint);waypoint=blocked.retreat({6,-4,0});
 CHECK(waypoint && *waypoint==BlockPos({0,0,0}));
 blocked.skipBlocked(*waypoint);CHECK(!blocked.retreat({6,-4,0}));
 // Escape from a flat cave floor to a raised waypoint requires a placed step.
 testworld::reset();auto& world=World::get();
 CHECK(openToSky(world,{0,0,0}));
 testworld::put({0,4,0},"stone");CHECK(!openToSky(world,{0,0,0}));
 testworld::put({0,4,0},"oak_leaves");CHECK(openToSky(world,{0,0,0}));
 CHECK(!openToSky(world,{33,0,0}));testworld::reset();
 Goal goal;goal.type=Goal::Type::Block;goal.x=1;goal.y=1;goal.z=0;
 Pathfinder::Budget budget;budget.maxNodes=2048;budget.timeoutMs=budget.failureTimeoutMs=200;
 auto path=Pathfinder::calculate({0,0,0},goal,budget);CHECK(!path||!path->complete);
 budget.bridgeTerrain=true;
 path=Pathfinder::calculate({0,0,0},goal,budget);CHECK(path&&path->complete);
 CHECK(!path->edges.empty()&&!path->edges.front().toPlace.empty());
 const auto placement=path->edges.front().toPlace.front();
 CHECK(placement.target!=BlockPos({0,0,0}));
 CHECK(world.canWalkOn(placement.click));
 testworld::put(placement.target,"cobblestone");
 path=Pathfinder::calculate({0,0,0},goal,budget);CHECK(path&&path->complete&&path->edges.front().toPlace.empty());
 testworld::reset();testworld::put({1,-1,0},"air");
 path=Pathfinder::calculate({0,0,0},goal,budget);CHECK(path&&path->complete);
 CHECK(path->edges.front().toPlace.size()==2);
 CHECK(path->edges.front().toPlace[0].target==BlockPos({1,-1,0}));
 CHECK(path->edges.front().toPlace[1].click==path->edges.front().toPlace[0].target);
 budget.protectedCells={{1,-1,0},{1,0,0}};
 path=Pathfinder::calculate({0,0,0},goal,budget);CHECK(!path||!path->complete);
 budget.protectedCells.clear();
 testworld::reset();testworld::put({1,1,0},"lava");
 path=Pathfinder::calculate({0,0,0},goal,budget);CHECK(!path||!path->complete);
 testworld::reset();testworld::put({0,2,0},"stone");
 path=Pathfinder::calculate({0,0,0},goal,budget);
 CHECK(!path||!path->complete||path->edges.front().dest!=BlockPos({1,1,0}));
}
void stationApproachTests(){
 testworld::reset();testworld::put({1,1,0},"jungle_leaves");
 CHECK(surfaceHuntCandidate(World::get(),{0,0,0},{.5f,1.5f,.5f},{2.5f,1.f,.5f}));
 CHECK(huntSight(World::get(),{.5f,1.5f,.5f},{2.5f,1.5f,.5f},true));
 CHECK(!huntSight(World::get(),{.5f,1.5f,.5f},{2.5f,1.5f,.5f}));
 // Walking around the leaves restores a strike line without breaking the cover.
 const Goal animal{Goal::Type::Block,2,0,0,0};
 Pathfinder::Budget approach;approach.maxNodes=1024;approach.timeoutMs=approach.failureTimeoutMs=200;
 const auto route=Pathfinder::calculate({0,0,0},animal,approach);
 CHECK(route&&route->complete&&!route->edges.empty());
 CHECK(std::all_of(route->edges.begin(),route->edges.end(),[](const PathEdge& e){return e.toBreak.empty();}));
 CHECK(huntSight(World::get(),{2.5f,1.62f,.5f},{2.5f,1.5f,.5f}));
 testworld::reset();testworld::put({1,1,0},"stone");
 CHECK(!huntSight(World::get(),{.5f,1.5f,.5f},{2.5f,1.5f,.5f},true));

 testworld::reset();
 for(auto d:std::vector<BlockPos>{{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}})
  for(int y=0;y<=2;++y)testworld::put({d.x,y,d.z},"stone");
 CHECK(openToSky(World::get(),{0,0,0}));
 CHECK(!surfaceExit(World::get(),{0,0,0}));
 testworld::reset();CHECK(surfaceExit(World::get(),{0,0,0}));

 // A one-block step down onto an open, dry landing is an exit too.
 auto ledge=[]{
  testworld::reset();
  for(const auto d:std::vector<BlockPos>{{-1,0,0},{0,0,1},{0,0,-1}})
   for(int y=0;y<=2;++y)testworld::put({d.x,y,d.z},"stone");
  testworld::put({1,-1,0},"air");
 };
 ledge();CHECK(surfaceExit(World::get(),{0,0,0}));
 const Goal below{Goal::Type::Block,1,-1,0,0};
 Pathfinder::Budget dryBudget;dryBudget.maxNodes=2048;dryBudget.timeoutMs=dryBudget.failureTimeoutMs=200;
 const auto stepDown=Pathfinder::calculate({0,0,0},below,dryBudget);
 CHECK(stepDown&&stepDown->complete&&!stepDown->edges.empty());
 CHECK(stepDown->edges.front().kind==PathEdge::Kind::Descend);
 testworld::put({1,-1,0},"water");CHECK(!surfaceExit(World::get(),{0,0,0}));
 ledge();testworld::put({1,-2,0},"air");CHECK(!surfaceExit(World::get(),{0,0,0}));
 ledge();testworld::put({1,1,0},"stone");
 testworld::put({1,2,0},"stone");CHECK(!surfaceExit(World::get(),{0,0,0}));

 testworld::reset();auto& coverWorld=World::get();
 testworld::put({1,0,0},"short_grass");testworld::put({2,0,0},"snow_layer");
 auto cover=station::clearableTargets(coverWorld,{0,0,0},{});
 CHECK(std::find(cover.begin(),cover.end(),BlockPos{1,0,0})!=cover.end());
 CHECK(std::find(cover.begin(),cover.end(),BlockPos{2,0,0})!=cover.end());
 cover=station::clearableTargets(coverWorld,{0,0,0},{{1,0,0}});
 CHECK(std::find(cover.begin(),cover.end(),BlockPos{1,0,0})==cover.end());
 testworld::put({2,-1,0},"air");cover=station::clearableTargets(coverWorld,{0,0,0},{});
 CHECK(std::find(cover.begin(),cover.end(),BlockPos{2,0,0})==cover.end());
 testworld::reset();
 PlaceTask visible{{1,0,0},{1,-1,0},1};
 CHECK(station::visible(coverWorld,{.5f,1.62f,.5f},visible));
 testworld::put({1,0,0},"stone");CHECK(!station::visible(coverWorld,{.5f,1.62f,.5f},visible));
 testworld::reset();auto& world=World::get();
 for(int z=-32;z<=32;++z)for(int y=0;y<=2;++y)testworld::put({1,y,z},"stone");
 const BlockPos start{0,0,0},stand{2,0,0};
 const auto wayTo=[&](std::vector<BlockPos> places,bool dig,bool place){
  std::erase_if(places,[&](const BlockPos& p){return !station::usefulStand(world,p);});
  if(places.empty())return std::shared_ptr<const Path>{};
  auto search=station::approachSearch(start,std::move(places),dig,place);
  while(!search->run(std::numeric_limits<int>::max(),1)){} // However many ticks it takes.
  return station::approachPath(*search);
 };
 CHECK(!wayTo({stand},false,false));
 auto path=wayTo({stand},true,false);
 CHECK(path&&path->complete);
 CHECK(std::any_of(path->edges.begin(),path->edges.end(),[](const PathEdge& edge){return !edge.toBreak.empty();}));
 path=wayTo({{-9,0,0},stand,{-3,0,0}},true,false); // The nearest, and no wall to dig through.
 CHECK(path&&path->edges.back().dest==(BlockPos{-3,0,0})&&station::walkingOnly(*path));
 testworld::put(stand,"lava");CHECK(!wayTo({stand},true,true));
 testworld::reset();
 testworld::put({1,-1,0},"bedrock");CHECK(station::safeTarget(world,{1,0,0},start));
 testworld::put({1,-1,0},"diamond_ore");CHECK(station::safeTarget(world,{1,0,0},start));
 testworld::put({1,-1,0},"lava");CHECK(!station::safeTarget(world,{1,0,0},start));
}
void leafRouteTests(){
 testworld::reset();auto& world=World::get();
 CHECK(terrain14::leaves("oak_leaves")&&terrain14::leaves("leaves2"));
 CHECK(!terrain14::leaves("oak_log"));
 for(int z=-32;z<=32;++z)for(int y=0;y<=2;++y)testworld::put({1,y,z},"oak_leaves");
 CHECK(terrain14::diggable(world,{1,0,0}));
 CHECK(!terrain14::fullSupport26(world,{1,0,0})); // Do not rely on decaying foliage as a new scaffold support.
 Goal goal;goal.type=Goal::Type::Block;goal.x=2;
 Pathfinder::Budget b;b.maxNodes=2048;b.timeoutMs=b.failureTimeoutMs=200;b.digTerrain=true;b.tools={0,0,0,0};
 auto path=Pathfinder::calculate({0,0,0},goal,b);CHECK(path&&path->complete);
 CHECK(std::any_of(path->edges.begin(),path->edges.end(),[](const PathEdge& e){return !e.toBreak.empty();}));
 for(const auto& e:path->edges)for(auto p:e.toBreak)CHECK(terrain14::leaves(terrain14::name(world,p)));
 for(int z=-32;z<=32;++z)for(int y=0;y<=2;++y)testworld::put({1,y,z},"stone");
 // Two blocks of stone take 15 seconds by hand and one with an iron pickaxe.
 path=Pathfinder::calculate({0,0,0},goal,b);const double byHand=path&&path->complete?path->cost:1e9;CHECK(byHand>250);
 b.tools.pickaxe=3;path=Pathfinder::calculate({0,0,0},goal,b);CHECK(path&&path->complete&&path->cost<60);
 CHECK(digTicks("stone",{0,0,0,0})==158&&digTicks("stone",{1,0,0,0})==31&&digTicks("deepslate",{3,0,0,0})==23);
 CHECK(digTicks("dirt",{5,0,0,0})==26&&digTicks("dirt",{0,2,0,0})==13&&digTicks("oak_leaves",{0,0,0,0})==14);
 testworld::reset();
}
void foodSearchTests(){
 CHECK(huntApproachRadius({0,0,0},{1,-1,1})==0);
 CHECK(huntApproachRadius({0,0,0},{3,0,1})==1);
 testworld::reset();
 testworld::put({1,1,0},"stone");
 CHECK(!surfaceHuntCandidate(World::get(),{0,0,0},{.5f,1.62f,.5f},{5.5f,0.f,.5f},true));
 const auto blockedReads=testworld::readCount();CHECK(blockedReads<=3);
 std::cout<<"Animal behind wall: "<<blockedReads<<" world reads\n";
 testworld::reset();
 testworld::put({1,0,0},"stone");
 CHECK(!huntSight(World::get(),{.5f,.5f,.49f},{2.5f,.5f,2.49f}));
 CHECK(!huntSight(World::get(),{2.5f,.5f,2.49f},{.5f,.5f,.49f}));
 CHECK(huntSight(World::get(),{1.f,1.f,0.f},{1.f,1.f,0.f}));
 FoodRegions bounded;std::vector<BlockPos> regionsChecked;
 while(auto next=bounded.next({0,0,0})){
  CHECK(std::find(regionsChecked.begin(),regionsChecked.end(),*next)==regionsChecked.end());
  regionsChecked.push_back(*next);
  CHECK(regionsChecked.size()<=63);
 }
 CHECK(regionsChecked.size()==63);
 CHECK(std::find(regionsChecked.begin(),regionsChecked.end(),BlockPos{40,0,24})!=regionsChecked.end());
 // Count calls at the real BlockSource boundary, not elapsed wall-clock time.
 testworld::reset();const BlockPos feetForReads{0,0,0};
 const levibatone::sdk::Vec3 eyeForReads{.5f,1.62f,.5f},animalForReads{5.5f,0,.5f};
 for(int i=0;i<2;++i)CHECK(surfaceHuntCandidate(World::get(),feetForReads,eyeForReads,animalForReads));
 const auto repeated=testworld::readCount();testworld::reset();
 const bool outside=openToSky(World::get(),feetForReads);
 for(int i=0;i<2;++i)CHECK(surfaceHuntCandidate(World::get(),feetForReads,eyeForReads,animalForReads,outside));
 CHECK(testworld::readCount()+300<=repeated);

 testworld::reset();auto& huntWorld=World::get();
 const BlockPos hunter{0,0,0};const levibatone::sdk::Vec3 eye{.5f,1.62f,.5f},animal{5.5f,0.f,.5f};
 CHECK(surfaceHuntCandidate(huntWorld,hunter,eye,animal));
 CHECK(!surfaceHuntCandidate(huntWorld,hunter,eye,animal,false));
 testworld::put({2,1,0},"stone"); // Mob reported across a solid wall.
 CHECK(!surfaceHuntCandidate(huntWorld,hunter,eye,animal));
 testworld::reset();testworld::put({0,3,0},"stone"); // Hunter below terrain.
 CHECK(!surfaceHuntCandidate(huntWorld,hunter,eye,animal));
 testworld::reset();testworld::put({5,3,0},"stone"); // Animal in a cave.
 CHECK(!surfaceHuntCandidate(huntWorld,hunter,eye,animal));
 testworld::reset();CHECK(!surfaceHuntCandidate(huntWorld,hunter,eye,{5.5f,8.f,.5f}));
 testworld::put({0,3,0},"oak_leaves"); // Tree canopy is not a cave roof.
 CHECK(surfaceHuntCandidate(huntWorld,hunter,eye,animal));
 testworld::reset();

 FoodRegions regions;std::vector<BlockPos> attempted;
 for(int i=0;i<20;++i){auto next=regions.next({-1,0,-1});CHECK(next);
  CHECK(std::find(attempted.begin(),attempted.end(),*next)==attempted.end());attempted.push_back(*next);}
 regions.clear();auto negative=regions.next({-16,0,-16});CHECK(negative&&negative->x==8&&negative->z==-8);
 testworld::reset();auto& world=World::get();
 for(int z=-32;z<=32;++z)testworld::put({1,0,z},"water");
 CHECK(shallowWater(world,{1,0,0}));
 Goal goal;goal.type=Goal::Type::Block;goal.x=2;goal.y=0;goal.z=0;
 Pathfinder::Budget budget;budget.maxNodes=1024;budget.timeoutMs=budget.failureTimeoutMs=100;
 auto path=Pathfinder::calculate({0,0,0},goal,budget);CHECK(!path||!path->complete);
 budget.allowShallowWater=true;path=Pathfinder::calculate({0,0,0},goal,budget);CHECK(path&&path->complete);
 CHECK(std::all_of(path->edges.begin(),path->edges.end(),[](const PathEdge& e){return e.toBreak.empty();}));
 testworld::put({1,-1,0},"water");CHECK(!shallowWater(world,{1,0,0}));
 testworld::put({1,-1,0},"stone");testworld::put({1,1,0},"water");CHECK(!shallowWater(world,{1,0,0}));
 testworld::put({1,1,0},"air");testworld::put({2,0,0},"lava");CHECK(!shallowWater(world,{1,0,0}));

 // A wider, dry-bottomed stream must not turn a verified surface hunt into cave recovery.
 testworld::reset();
 for(int x=1;x<=3;++x)for(int z=-2;z<=2;++z)testworld::put({x,0,z},"water");
 const BlockPos middle{2,0,0};
 CHECK(!surfaceExit(world,middle));
 CHECK(keepFoodSurface(world,middle,true)&&!keepFoodSurface(world,middle,false));
 testworld::put({2,-1,0},"water");CHECK(!keepFoodSurface(world,middle,true));
 testworld::put({2,-1,0},"stone");testworld::put({2,3,0},"stone");
 CHECK(!keepFoodSurface(world,middle,true));

}
void netherPortalTests(){
 testworld::reset();auto& world=World::get();netherportal::Frame frame{{0,0,0},true};
 for(int x=1;x<=2;++x){testworld::put(frame.at(x,0),"obsidian");testworld::put(frame.at(x,4),"obsidian");}
 for(int y=1;y<=3;++y){testworld::put(frame.at(0,y),"obsidian");testworld::put(frame.at(3,y),"obsidian");}
 CHECK(netherportal::ring(world,frame));CHECK(!netherportal::active(world,frame));
 auto cells=netherportal::construction(frame);CHECK(cells.size()==14);
 CHECK(std::count_if(cells.begin(),cells.end(),[](const auto& c){return c.item=="obsidian";})==10);
 CHECK(netherportal::missingObsidian(world,frame)==0);
 auto protectedCells=netherportal::protectedCells(frame);CHECK(protectedCells.size()==20);
 CHECK(netherportal::find(world,{1,0,-2}));
 for(int x=1;x<=2;++x)for(int y=1;y<=3;++y)testworld::put(frame.at(x,y),"portal");
 CHECK(netherportal::active(world,frame));testworld::put(frame.at(2,4),"crying_obsidian");CHECK(!netherportal::ring(world,frame));
 testworld::reset();CHECK(netherportal::buildable(world,frame));CHECK(netherportal::missingObsidian(world,frame)==10);
 auto site=netherportal::site(world,{0,0,-2});CHECK(site);
 testworld::put(frame.at(1,1),"lava");CHECK(!netherportal::buildable(world,frame));
 const auto wheat=replantRule("minecraft:wheat"),wart=replantRule("nether_wart");
 CHECK(wheat.item=="wheat_seeds"&&wheat.support=="farmland");
 CHECK(wart.item=="nether_wart"&&wart.support=="soul_sand");
 CHECK(World::isCropName("minecraft:beetroot")&&replantRule("beetroot").item=="beetroot_seeds");
 CHECK(replantRule("cocoa").item.empty()&&replantRule("stone").item.empty());
 CHECK(interceptsFoodUse("crafting_table")&&interceptsFoodUse("red_shulker_box")&&!interceptsFoodUse("stone"));
 CHECK(interceptsFoodUse("minecraft:oak_trapdoor")&&interceptsFoodUse("fence_gate")&&interceptsFoodUse("stone_button"));
 CHECK(!permitsFoodUse(false,true,{})&&!permitsFoodUse(true,false,{})&&permitsFoodUse(false,false,{}));
 const auto corner=v18::ray({.5f,1.5f,.5f},{0.f,45.f},[](BlockPos){return true;});
 CHECK(!corner.valid&&corner.uncertain);
 const auto clear=v18::ray({.5f,1.5f,.5f},{0.f,0.f},[](BlockPos){return true;});
 CHECK(!clear.valid&&!clear.uncertain);
}
void endPortalTests(){
 testworld::reset();auto& world=World::get();BlockPos center{0,0,0};
 auto frames=endportal::frames(center);CHECK(frames.size()==12);
 for(auto p:frames)testworld::put(p,"end_portal_frame");
 CHECK(endportal::ring(world,center));CHECK(!endportal::active(world,center));
 CHECK(endportal::find(world,{0,1,-3})==center);
 for(int x=-1;x<=1;++x)for(int z=-1;z<=1;++z)testworld::put({x,0,z},"end_portal");
 CHECK(endportal::active(world,center));
 testworld::put({0,0,0},"air");CHECK(!endportal::active(world,center));
 testworld::put(frames[0],"air");CHECK(!endportal::ring(world,center));
 int a=1,b=2;
 CHECK(endportal::eyeChange(12,11,&a,&b)==endportal::EyeChange::Inserted);
 CHECK(endportal::eyeChange(12,11,&a,&a)==endportal::EyeChange::Unexpected);
 CHECK(endportal::eyeChange(12,10,&a,&b)==endportal::EyeChange::Unexpected);
 CHECK(endportal::eyeChange(12,12,&a,&b)==endportal::EyeChange::None);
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
 CHECK(v13::preferArmorForRoute("diamond_helmet","iron_helmet",true));
 CHECK(v13::preferArmorForRoute("golden_boots","iron_boots",true));
 CHECK(!v13::preferArmorForRoute("iron_boots","golden_boots",true));
 CHECK(!v13::preferArmorForRoute("iron_helmet","diamond_helmet",true));

 v13::Snapshot inventory;inventory.size=36;
 for(int i=0;i<9;++i)inventory.slots[i]={"iron_pickaxe",1};inventory.slots[8]={"dirt",32};inventory.slots[9]={"furnace",1};
 CHECK(!v13::hotbarRoom(inventory)&&v13::inventoryRoom(inventory));CHECK(v13::hotbarSpare(inventory)=="dirt");
 inventory.slots[0]={"wooden_pickaxe",1};CHECK(v13::hotbarSpare(inventory)=="wooden_pickaxe");
 v13::Snapshot full;full.size=36;full.slots.fill({"iron_pickaxe",1});
 full.slots[0]={"stone",17};full.slots[1]={"stone",4};
 full.slots[9]={"stone",47};full.slots[10]={"stone",64};full.slots[11]={"stone",64};
 CHECK(v13::mergeableHotbarStack(full)=="stone");
 full.slots[9].count=48;CHECK(v13::mergeableHotbarStack(full).empty());
 CHECK(v13::conserved({{"furnace",1}},{{"furnace",1},{"coal",2}}));CHECK(!v13::conserved({{"furnace",1}},{}));
}
static void activeNetherPortalTests(){
 using netherportal::Transition;
 CHECK(netherportal::transition(0,-1,1)==Transition::Waiting);
 CHECK(netherportal::transition(0,0,1)==Transition::Waiting);
 CHECK(netherportal::transition(0,1,1)==Transition::Arrived);
 CHECK(netherportal::transition(0,2,1)==Transition::Unexpected);
 CHECK(netherportal::transition(1,0,0)==Transition::Arrived);
 CHECK(netherportal::transition(0,2,2)==Transition::Arrived);
 CHECK(!netherportal::hasDimensionChanged(0,-1));
 CHECK(!netherportal::hasDimensionChanged(-1,1));
 CHECK(netherportal::hasDimensionChanged(0,1));
 testworld::reset();auto& world=World::get();
 const netherportal::Frame unlit{{-4,0,-1},true},lit{{2,0,1},true};
 auto build=[&](const auto& frame){
  for(const auto& cell:netherportal::construction(frame))testworld::put(cell.position,cell.item);
 };
 build(unlit);build(lit);
 CHECK(netherportal::find(world,{0,1,0})&&!netherportal::findActive(world,{0,1,0}));
 for(int x=1;x<=2;++x)for(int y=1;y<=3;++y)testworld::put(lit.at(x,y),"portal");
 const auto active=netherportal::findActive(world,{0,1,0});
 CHECK(active&&active->origin==lit.origin&&active->alongX);
 auto entries=netherportal::entryOptions(world,lit);
 CHECK(entries.size()==4); // all four lower, cardinal entries
 for(const auto& entry:entries){
  CHECK(entry.step.jump&&entry.step.enterPortal&&entry.step.dest.y==entry.stand.y+1);
  CHECK(entry.stand.x==entry.step.dest.x&&std::abs(entry.stand.z-entry.step.dest.z)==1);
 }
 const auto opening=lit.at(1,1);
 testworld::put({opening.x,opening.y+1,opening.z-1},"stone"); // takeoff overhang
 testworld::put({opening.x,opening.y-1,opening.z+1},"stone"); // one higher safe side
 entries=netherportal::entryOptions(world,lit);
 CHECK(std::none_of(entries.begin(),entries.end(),[&](const auto& e){return e.step.dest==opening&&e.stand.z<opening.z;}));
 CHECK(std::any_of(entries.begin(),entries.end(),[&](const auto& e){return e.step.dest==opening&&e.stand.z>opening.z&&!e.step.jump;}));
 testworld::put(lit.at(2,3),"air");
 CHECK(!netherportal::findActive(world,{0,1,0}));
 CHECK(netherportal::entryOptions(world,lit).empty());
}

static void ringSurveyTests(){
 testworld::reset();auto& world=World::get();
 const BlockPos from{0,3,0},ring{8,-10,-7};
 for(const auto& p:endportal::frames(ring))testworld::put(p,"end_portal_frame");
 endportal::RingSurvey survey;survey.start(from);
 auto reads=testworld::readCount();
 CHECK(survey.tick(world,64)==endportal::RingSurvey::State::Searching);
 CHECK(testworld::readCount()-reads<=64);
 for(int i=0;i<350&&survey.active();++i)survey.tick(world,64);
 CHECK(survey.result()&&*survey.result()==ring);
 testworld::put(endportal::frames(ring)[0],"air");survey.start(from);
 for(int i=0;i<350&&survey.active();++i)survey.tick(world,64);
 CHECK(!survey.result()&&survey.tick(world)==endportal::RingSurvey::State::Exhausted);
}
static int escape(BlockPos at){
 const auto& world=World::get();int steps=0;
 while(!liquid::shore(world,at)){
  const auto step=liquid::nextStep(world,at);if(!step||++steps>40)return -1;
  const auto& next=step->next;
  CHECK(std::abs(next.x-at.x)+std::abs(next.y-at.y)+std::abs(next.z-at.z)==1);at=next;
 }
 return steps;
}
static void liquidTests(){
 // A pool three blocks deep: rise, then step out at its rim.
 testworld::reset();auto& world=World::get();
 for(int x=-3;x<=3;++x)for(int z=-3;z<=3;++z)for(int y=-3;y<=-1;++y)testworld::put({x,y,z},"water");
 CHECK(!liquid::shore(world,{0,-3,0})&&liquid::shore(world,{4,0,0}));
 CHECK(escape({0,-3,0})==7);
 // Bobbing at the surface must not change the direction.
 const auto under=liquid::nextStep(world,{2,-1,0}),above=liquid::nextStep(world,{2,0,0});
 CHECK(under&&above&&under->towards.x==3&&above->towards.x==3&&under->towards.z==0);
 // Lava in the pool is avoided from water, but crossed when already burning.
 for(int z=-3;z<=3;++z)for(int y=-3;y<=-1;++y)testworld::put({2,y,z},"lava");
 for(auto p=std::optional<BlockPos>{BlockPos{1,-1,0}};!liquid::shore(world,*p);){const auto step=liquid::nextStep(world,*p);CHECK(step&&!liquid::lava(world,step->next));p=step->next;}
 CHECK(escape({2,-2,0})>0);
 // Sealed in: no shore, so the caller only stays afloat.
 testworld::reset();testworld::put({0,-5,0},"water");CHECK(!liquid::nextStep(world,{0,-5,0}));

 CHECK(oreDepth("deepslate_diamond_ore")==-53&&oreDepth("iron_ore")==16&&!oreDepth("coal_ore")&&!oreDepth("oak_log"));
}
static void blueprintTests(){
 testworld::reset();auto& world=World::get();
 const auto none=[](const BlockPos&){return false;};
 const auto from=[&](const BlockPos& target,bool breaking=false,int raise=0,bool overlooking=false){return blueprint::spots(world,target,breaking,raise,overlooking,none);};
 // The player stands in the cell that has to be filled: step aside.
 const BlockPos feet{0,0,0};
 auto aside=from(feet);CHECK(!aside.empty());
 for(auto p:aside){
  CHECK(p!=feet);
  auto face=blueprint::visibleFace(world,{p.x+.5f,p.y+1.62f,p.z+.5f},feet);
  CHECK(face&&face->target==feet&&world.canWalkOn(face->click));
 }
 // Nothing to click in mid-air until the cell below exists.
 CHECK(from({3,1,0}).empty());
 testworld::put({3,0,0},"stone");CHECK(!from({3,1,0}).empty());
 // A chest would open instead of supporting a block.
 testworld::put({3,0,0},"chest");CHECK(from({3,1,0}).empty());
 CHECK(!from({3,0,0},true).empty());
 for(auto p:from({3,-1,0},true))CHECK(!(p==BlockPos{3,0,0}));
 // A high cell has no place on the ground, but one on top of a scaffold.
 testworld::put({3,6,0},"stone");CHECK(from({3,7,0}).empty());
 CHECK(from({3,7,0},false,5,true).empty());
 const auto high=from({3,7,0},false,6,true);CHECK(!high.empty());
 for(auto p:high)CHECK(p.y==0&&blueprint::overlooks({3,7,0},p,6)&&world.canWalkOn({p.x,-1,p.z}));
 // Not where the plan needs the space, nor under a roof.
 CHECK(blueprint::spots(world,{3,7,0},false,6,true,[](const BlockPos& p){return p.y==2;}).empty());
 for(auto p:high)testworld::put({p.x,7,p.z},"stone");
 CHECK(from({3,7,0},false,6,true).empty());

 // The route goes to the closest of several places.
 testworld::reset();
 const auto any=Goal::any({0,0,0},{{6,0,0},{0,0,-3},{0,4,2}});CHECK(any.radius==6);
 const auto path=Pathfinder::calculate(feet,any,{});CHECK(path&&path->complete&&path->edges.back().dest==(BlockPos{0,0,-3}));
 RoutePlanner planner;Pathfinder::Budget budget;
 CHECK(planner.next(feet,any,budget,1000).path->edges.back().dest==(BlockPos{0,0,-3}));
 CHECK(planner.next(feet,Goal::any({0,0,0},{{6,0,0}}),budget,1000).path->edges.back().dest==(BlockPos{6,0,0}));

 // Only blocks that come back when dug up again.
 CHECK(blueprint::scaffoldItem({{"dirt",2},{"cobblestone",9}},2)=="dirt");
 CHECK(blueprint::scaffoldItem({{"dirt",2},{"cobblestone",9}},3).empty());
 CHECK(blueprint::scaffoldItem({{"dirt",2},{"cobblestone",9},{"stone_pickaxe",1}},3)=="cobblestone");
 CHECK(blueprint::scaffoldItem({{"oak_planks",4},{"sand",64},{"glass",64}},4)=="oak_planks");

 // A flower is narrower than its cell, and what lies flat needs an exact look.
 CHECK(!terrain14::partial("stone")&&!terrain14::partial("oak_leaves"));
 CHECK(terrain14::partial("poppy")->tolerance>.5f&&terrain14::partial("snow_layer")->tolerance<.5f&&terrain14::partial("wheat")->tolerance<.5f);
 testworld::reset();testworld::put({2,0,0},"poppy");
 CHECK(blueprint::visibleBlock(world,{.5f,1.62f,.5f},{2,0,0}));
 testworld::put({1,0,0},"stone");CHECK(!blueprint::visibleBlock(world,{.5f,1.62f,.5f},{2,0,0}));

 blueprint::Plan plan;
 plan.add({1,2,0},"glass");plan.add({0,0,0},"stone");plan.add({0,1,0},"air");plan.sort();
 CHECK(plan.at({1,2,0})=="glass"&&plan.at({0,1,0})=="air"&&plan.at({5,5,5}).empty());
 CHECK(plan.solid({0,0,0})&&!plan.solid({0,1,0})&&!plan.solid({5,5,5}));
 int cells=0;plan.each([&](const BlockPos& p,std::string_view){CHECK(p.y==cells);++cells;});CHECK(cells==3);

 testworld::put({4,1,0},"oak_leaves");testworld::put({4,2,0},"oak_leaves");testworld::put({4,0,1},"oak_log");
 // The closest first, and only then what grows further away.
 testworld::put({5,0,1},"poppy");testworld::put({6,0,0},"poppy");testworld::put({6,1,0},"oak_leaves");
 CHECK(blueprint::coverAround(world,{4,0,0},none).size()==3);
 CHECK(blueprint::coverAround(world,{4,0,0},[](const BlockPos& p){return p.x<6;})==(std::vector<BlockPos>{{6,1,0}}));

 // Shut in by finished work: the only way out is through what may be dug.
 testworld::reset();
 for(int x=-1;x<=1;++x)for(int z=-1;z<=1;++z)for(int y=0;y<4;++y)if(x||z||y>2)testworld::put({x,y,z},"dirt");
 Pathfinder::Budget dig;dig.digTerrain=true;dig.maxNodes=2000;
 CHECK(Pathfinder::calculate(feet,Goal::any(feet,{{4,0,0}}),dig)->complete);
 dig.keep=[](const BlockPos& p){return p.x!=-1||p.z;};
 const auto out=Pathfinder::calculate(feet,Goal::any(feet,{{4,0,0}}),dig);CHECK(out&&out->complete);
 for(const auto& edge:out->edges)for(const auto& p:edge.toBreak)CHECK(p.y<0||(p.x==-1&&p.z==0));
 CHECK(terrain14::building("cobblestone")&&terrain14::building("red_sandstone")&&!terrain14::building("stone")&&!terrain14::building("dirt"));

 using Passes=blueprint::Passes<int>;Passes passes;
 CHECK(passes.finished()==Passes::Next::Done);
 passes.defer(1);CHECK(passes.finished()==Passes::Next::Done&&passes.pending()==1);
 passes.placed();CHECK(passes.finished()==Passes::Next::Again);
 CHECK(passes.take()==std::vector<int>{1});CHECK(passes.pending()==0);
 passes.deferMissing(2,"glass");CHECK(passes.finished()==Passes::Next::WaitForMaterial&&passes.lacking().at("glass")==1);
 passes.take();CHECK(passes.lacking().empty()&&passes.finished()==Passes::Next::Done);
 passes.deferScaffold(3,4);passes.deferScaffold(4,2);CHECK(passes.finished()==Passes::Next::WaitForMaterial&&passes.scaffold()==2);
 passes.take();CHECK(!passes.scaffold()&&passes.finished()==Passes::Next::Done);
}
static void towerTests(){
 using Step=TowerStep::Action;
 // A jump as in the game, with a button that takes up to four ticks to arrive.
 for(int lag=0;lag<=4;++lag){
  TowerStep tower;TowerStep::Observation o;std::deque<bool> sent;
  float speed=0;int presses=0;bool use=false,done=false;
  for(int t=0;t<200&&!done;++t){
   o.aimed=t>8;o.ready=o.aimed&&o.height==0;
   const auto action=tower.tick(o);CHECK(action!=Step::Failed);
   CHECK(o.aimed||action==Step::Aim);
   if(action==Step::Press){CHECK(o.height>=1);use=true;++presses;}
   if(action==Step::Release)use=false;
   done=action==Step::Raised;
   sent.push_back(use);bool arrived=false;
   if(int(sent.size())>lag){arrived=sent.front();sent.pop_front();}
   if(arrived&&o.height>=1)o.placed=true;
   const float floor=o.placed?1.f:0.f;
   if(action==Step::Jump&&o.height==floor)speed=.42f;
   o.height+=speed;speed=(speed-.08f)*.98f;
   if(o.height<=floor){o.height=floor;speed=0;}
  }
  CHECK(done&&o.placed&&o.height==1&&presses==1);
 }
 // A branch above cuts the jump short: a late button has to be pressed sooner.
 for(int lag=0;lag<=4;++lag){
  TowerStep tower;TowerStep::Observation o;o.aimed=true;std::deque<bool> sent;
  float speed=0;bool use=false,done=false;
  for(int t=0;t<400&&!done;++t){
   o.ready=o.height==0;const auto action=tower.tick(o);CHECK(action!=Step::Failed);
   if(action==Step::Press)use=true;
   if(action==Step::Release)use=false;
   done=action==Step::Raised;sent.push_back(use);bool arrived=false;
   if(int(sent.size())>lag){arrived=sent.front();sent.pop_front();}
   if(arrived&&o.height>=1)o.placed=true;
   const float floor=o.placed?1.f:0.f;
   if(action==Step::Jump&&o.height==floor)speed=.42f;
   o.height+=speed;speed=(speed-.08f)*.98f;
   if(o.height>=1.2f&&!o.placed){o.height=1.2f;speed=-.0784f;}
   if(o.height<=floor){o.height=floor;speed=0;}
  }
  CHECK(done);
 }
 // Nothing appears: four jumps, then it gives up. The button is never left held.
 TowerStep tower;TowerStep::Observation o;o.ready=o.aimed=true;
 float speed=0;int presses=0,releases=0;bool failed=false;
 for(int t=0;t<400&&!failed;++t){
  o.ready=o.height==0;const auto action=tower.tick(o);
  presses+=action==Step::Press;releases+=action==Step::Release;failed=action==Step::Failed;
  if(action==Step::Jump&&o.height==0)speed=.42f;
  o.height+=speed;speed=(speed-.08f)*.98f;if(o.height<=0){o.height=0;speed=0;}
 }
 CHECK(failed&&presses==4&&releases==4&&tower.reason()=="the block was not placed");
 tower.reset();o={};o.clear=false;CHECK(tower.tick(o)==Step::Failed);
 tower.reset();o={};o.gameplay=false;CHECK(tower.tick(o)==Step::Failed);
 // The camera drifted off: a block would land beside the footing.
 tower.reset();o={};o.ready=o.aimed=true;CHECK(tower.tick(o)==Step::Jump);
 o.aimed=false;o.height=1.1f;CHECK(tower.tick(o)==Step::Wait);
}
int main(){try{liquidTests();blueprintTests();towerTests();activeNetherPortalTests();ringSurveyTests();progressTests();looseTests();terrainTests();returnTests();stationApproachTests();leafRouteTests();foodSearchTests();netherPortalTests();endPortalTests();jumpTests();hotbarTests();std::cout<<"placement/terrain/path/hotbar: passed\n";}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
