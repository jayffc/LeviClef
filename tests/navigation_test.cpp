#include "bot/BlockScan.hpp"
#include "bot/Executor.hpp"
#include "bot/MovementClearance.hpp"
#include "bot/OreMap.hpp"
#include "bot/PlayerPosition.hpp"
#include "bot/RoutePlanner.hpp"
#include "bot/Settings.hpp"
#include "bot/StrongholdSurvey.hpp"
#include "bot/EndRecon.hpp"
#include "core/GameActions.hpp"
#include "levibatone/sdk/input/MoveInput.hpp"
#include "world_fixture.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace levibatone::core { GameActions actions; }
using namespace levibatone;
using namespace levibatone::bot;
#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(std::string(#__VA_ARGS__)+" at line "+std::to_string(__LINE__)); } while(false)

static Pathfinder::Budget budget() {
    Pathfinder::Budget b;
    b.maxNodes = 1024;
    b.timeoutMs = b.failureTimeoutMs = 5000;
    return b;
}

static auto route(BlockPos start, BlockPos end, const Pathfinder::Budget& b) {
    return Pathfinder::calculate(start, {Goal::Type::Block,end.x,end.y,end.z}, b);
}

struct Walker {
    sdk::Player player;
    Executor executor;
    void at(float x, float y, float z) { player.location = {x,y+1.62f,z}; }
    bool jump() const { return sdk::testFlag(sdk::testInput.mRawInputState, sdk::MoveInputFlag::JumpDown); }
    bool neutral() const {
        return sdk::testInput.mRawInputState.flags.none() && sdk::testInput.mMove.x==0 && sdk::testInput.mMove.y==0;
    }
    auto tick() { return executor.tick(&player); }
    Walker() { testworld::reset(); sdk::testInput={}; at(.5f,0,.5f); }
};

static void budgetAndReadTests() {
    const BlockPos start{0,0,0}, end{12,0,0};
    for (bool forest : {false, true}) {
        testworld::reset();
        if (forest) for (int z=-5; z<=5; ++z) for (int y=0; y<=2; ++y)
            testworld::put({4,y,z}, "oak_leaves");
        auto b=budget();
        b.digTerrain=forest;
        auto path=route(start,end,b);
        CHECK(path && path->complete && path->edges.back().dest==end);
        // 1.6.12 used 4,376 and 13,810 reads on these identical worlds.
        const auto reads=testworld::readCount();
        CHECK(reads < (forest ? 1800u : 700u));
        std::cout << (forest ? "Leaf barrier" : "Flat route") << ": " << reads << " world reads\n";
    }
    testworld::reset();
    auto b=budget(); b.maxNodes=1;
    auto partial=route(start,end,b);
    CHECK(partial && !partial->complete && partial->size()==1);
    CHECK(partial->edges.front().dest==BlockPos{1,0,0} && Pathfinder::lastStats().nodesConsidered==1);
    auto one=route(start,{1,0,0},b);
    CHECK(one && one->complete && one->size()==1);
    CHECK(route(start,start,b)->complete);
    testworld::put({1,0,0},"bedrock");
    auto changed=route(start,{1,0,0},b);
    CHECK(changed && !changed->complete);
}

static void waterTests() {
    Walker w;
    const BlockPos start{0,0,0}, end{2,0,0}, stream{1,0,0};
    for (int z=-32; z<=32; ++z) testworld::put({1,0,z},"water");
    auto b=budget(); b.allowShallowWater=true;
    auto path=route(start,end,b);
    CHECK(path && path->complete && path->size()==2);
    auto first=path->prefix(1);
    CHECK(!first->complete && first->allowShallowWater && first->cost==path->edges.front().cost);
    w.executor.setPath(path);
    CHECK(!w.tick() && !w.neutral());
    w.at(1.5f,0,.5f);
    CHECK(!w.tick() && w.executor.hasPath() && !w.neutral());
    w.at(2.5f,0,.5f); CHECK(!w.tick() && !w.executor.hasPath() && w.neutral());

    // Running water is waded through like the still kind; it once ended the route.
    testworld::put(stream,"flowing_water");
    w.at(.5f,0,.5f);w.executor.setPath(path);
    CHECK(!w.tick() && w.executor.hasPath() && !w.neutral());
    w.at(1.5f,0,.5f); CHECK(!w.tick() && w.executor.hasPath() && !w.neutral());
    w.at(2.5f,0,.5f); CHECK(!w.tick() && !w.executor.hasPath() && w.neutral());

    for (auto change : {"lava", "deep"}) {
        testworld::put(stream,"water");testworld::put({1,-1,0},"stone");
        w.at(.5f,0,.5f);w.executor.setPath(path);CHECK(!w.tick());
        if (std::string_view(change)=="deep") testworld::put({1,-1,0},"water");
        else testworld::put(stream,change);
        auto failed=w.tick();
        CHECK(failed && failed->first==start && failed->second==stream && w.neutral());
    }
    testworld::reset();
    testworld::put({1,-1,0},"water");
    auto down=route(start,{1,-1,0},b);
    CHECK(down && down->complete && down->size()==1);
    w.at(.5f,0,.5f);w.executor.setPath(down);
    CHECK(!w.tick() && !w.neutral());
    testworld::put({1,1,0},"stone");
    CHECK(w.tick() && w.neutral());
    auto detour=route(start,{1,-1,0},b);
    CHECK(!detour->complete || detour->size()>1);
    CHECK(!bodyCellOpen(World::get(),{1,-1,0},false));
}

// A canal four blocks deep, its surface one block below the banks.
static void canal(int from, int to) {
    testworld::reset();
    for (int x=from; x<=to; ++x) for (int z=-32; z<=32; ++z) for (int y=-4; y<=-1; ++y) testworld::put({x,y,z},"water");
}
static void swimTests() {
    using Swim = Pathfinder::Swim; using Water = PathEdge::Water;
    Walker w;
    const World& world = World::get();
    const BlockPos start{0,0,0}, end{8,0,0};
    canal(1,6);
    auto b=budget(); b.allowShallowWater=true;
    CHECK(!route(start,end,b)->complete);
    b.swim=Swim::Cross;
    const auto path=route(start,end,b);
    CHECK(path->complete && path->size()==8);
    CHECK(path->edges[0].water==Water::Swim && path->edges[0].dest==BlockPos{1,-1,0});
    CHECK(path->edges[6].water==Water::Leave && path->edges[6].dest==BlockPos{7,0,0} && path->edges[7].water==Water::None);

    // Jump is held in the water only, also while coming up after the drop.
    w.executor.setPath(path);
    CHECK(!w.tick() && !w.neutral() && !w.jump() && w.executor.swimming());
    w.at(1.5f,-.5f,.5f); CHECK(!w.tick() && w.jump());
    w.at(2.5f,-2.6f,.5f); CHECK(!w.tick() && w.jump() && w.executor.swimming());
    for (int x=3; x<=6; ++x) {w.at(x+.5f,-.5f,.5f); CHECK(!w.tick() && w.jump());}
    w.at(7.2f,.2f,.5f); CHECK(!w.tick() && !w.jump() && w.executor.swimming());
    w.at(7.5f,0,.5f); CHECK(!w.tick() && !w.jump());
    w.at(8.5f,0,.5f); CHECK(!w.tick() && !w.executor.hasPath() && !w.executor.swimming() && w.neutral());
    // The water is checked again on the way.
    w.at(.5f,0,.5f); w.executor.setPath(path); CHECK(!w.tick());
    testworld::put({1,-1,1},"lava"); CHECK(w.tick() && w.neutral());

    // A near bridge is worth the way, a far one is not.
    for (const auto& [z, bridge] : {std::pair{5,true},{24,false}}) {
        canal(1,6);
        for (int x=1; x<=6; ++x) testworld::put({x,-1,z},"stone");
        const auto way=route(start,end,b);
        CHECK(way->complete && (way->edges[0].water==Water::None)==bridge);
    }
    // Only a journey may end afloat.
    canal(1,6);
    const Goal middle{Goal::Type::XZ,3,0,0};
    const auto dry=Pathfinder::calculate(start,middle,b);
    CHECK(!dry->complete && (dry->edges.empty() || dry->edges.back().water!=Water::Swim));
    b.swim=Swim::Float;
    const auto wet=Pathfinder::calculate(start,middle,b);
    CHECK(wet->complete && wet->edges.back().dest==BlockPos{3,-1,0});
    // The nearest way out.
    b.swim=Swim::Cross;
    const auto out=Pathfinder::calculate({3,-1,0},{Goal::Type::Land},b);
    CHECK(out->complete && out->edges.back().dest.x==0 && out->edges.back().water==Water::Leave);
    // A bank two blocks high, or without headroom, cannot be climbed.
    for (int z=-32; z<=32; ++z) testworld::put({7,0,z},"stone");
    CHECK(!route(start,{8,1,0},b)->complete);
    canal(1,6);
    for (int z=-32; z<=32; ++z) testworld::put({6,1,z},"stone");
    CHECK(!route(start,end,b)->complete);

    canal(1,6);
    for (int y : {-4,-1,0}) CHECK(swim::surface(world,{3,y,0})==BlockPos{3,-1,0});
    CHECK(!swim::surface(world,start) && !swim::surface(world,{3,2,0}));
    testworld::put({3,0,0},"stone"); CHECK(!swim::surface(world,{3,-3,0})); // No air there.
}

static void liveTerrainTests() {
    Walker w;
    auto b=budget();
    auto path=route({0,0,0},{4,0,0},b);
    CHECK(path && path->complete && path->size()==4);
    w.executor.setPath(path);
    CHECK(!w.tick() && !w.neutral());
    w.at(1.5f,0,.5f);CHECK(!w.tick());
    testworld::put({2,-1,0},"air"); // Floor disappears midway through a committed batch.
    auto blocked=w.tick();
    CHECK(blocked && blocked->first==BlockPos{1,0,0} && blocked->second==BlockPos{2,0,0});
    CHECK(w.neutral());
    testworld::put({2,-1,0},"stone");
    b.avoidEdges.push_back(*blocked);
    auto detour=route({1,0,0},{4,0,0},b);
    CHECK(detour && detour->complete && detour->edges.front().dest!=blocked->second);

    testworld::reset();
    auto diagonal=route({0,0,0},{1,0,1},budget());
    CHECK(diagonal->size()==1 && diagonal->edges.front().kind==PathEdge::Kind::Diagonal);
    w.at(.5f,0,.5f);w.executor.setPath(diagonal);CHECK(!w.tick());
    testworld::put({1,1,0},"iron_bars");
    CHECK(w.tick() && w.neutral());
    for (auto block : {"glass_pane","oak_fence","cobblestone_wall","oak_fence_gate"}) {
        testworld::put({1,0,0},block);
        CHECK(!World::get().canWalkOn({1,0,0}) && !bodyCellOpen(World::get(),{1,0,0},false));
    }
    testworld::put({1,0,0},"tinted_glass");
    CHECK(World::get().canWalkOn({1,0,0}) && !bodyCellOpen(World::get(),{1,0,0},false));
}

static void jumpsAndTurns() {
    Walker w;
    testworld::put({1,0,0},"stone");
    testworld::put({0,2,1},"oak_leaves"); // Side overhang clips the off-center player.
    auto step=route({0,0,0},{1,1,0},budget());
    CHECK(step->complete && step->size()==1 && step->edges.front().jump);
    w.at(.5f,0,.82f);w.executor.setPath(step);
    CHECK(!w.tick() && !w.jump() && sdk::testInput.mMove.y<0);
    w.at(.5f,0,.5f);CHECK(!w.tick() && w.jump());
    testworld::put({0,3,0},"stone"); // A higher roof over the takeoff column is outside this step.
    w.at(.9f,1.01f,.5f);CHECK(!w.tick() && w.executor.hasPath());
    w.at(1.3f,1.2f,.5f);CHECK(!w.tick() && w.executor.hasPath());
    w.at(1.5f,1,.5f);CHECK(!w.tick() && !w.executor.hasPath() && w.neutral());
    w.at(.5f,0,.5f);w.executor.setPath(step);testworld::put({0,2,0},"stone");
    CHECK(w.tick() && w.neutral());

    testworld::reset();
    auto turn=std::make_shared<Path>();
    turn->edges={PathEdge{{1,0,0}},PathEdge{{1,0,1}}};
    w.at(1.01f,0,.5f);w.executor.setPath(turn);
    CHECK(!w.tick() && w.executor.snapshot().edgeIndex==0);
    w.at(1.5f,0,.5f);CHECK(!w.tick() && w.executor.snapshot().edgeIndex==1);
}

static void stagedTerrainActions() {
    Walker w;
    auto path=std::make_shared<Path>();
    PathEdge edge{{1,0,0}};
    edge.toBreak={{1,0,0}};
    edge.toPlace={{{1,-1,0},{0,-1,0},5}};
    path->edges={edge};
    testworld::put({1,0,0},"stone");testworld::put({1,-1,0},"air");
    core::actions.applyTurnDelta=[](sdk::Actor*,const sdk::Vec2&) {};
    int breaks=0,places=0;
    struct Calls {int* breaks; int* places;} calls{&breaks,&places};
    core::actions.gameMode.store(&calls);
    core::actions.startDestroy=[](void* mode,const void*,std::uint8_t,bool* instant) {
        ++*static_cast<Calls*>(mode)->breaks;
        *instant=true; // Confirmation still comes from the world on the next tick.
        return true;
    };
    core::actions.startBuild=[](void* mode,const void*,std::uint8_t,std::uint32_t) {
        ++*static_cast<Calls*>(mode)->places;
    };
    w.executor.setPath(path);CHECK(!w.tick() && breaks==1 && places==0 && w.neutral());
    testworld::put({1,0,0},"air");
    CHECK(!w.tick() && places==1 && w.neutral());
    CHECK(!w.tick() && places==1 && w.neutral());
    testworld::put({1,-1,0},"cobblestone");
    CHECK(!w.tick() && !w.neutral());
    w.at(1.5f,0,.5f);CHECK(!w.tick() && !w.executor.hasPath() && w.neutral());
    core::actions.gameMode.store(nullptr);core::actions.startDestroy.store(nullptr);
    core::actions.startBuild.store(nullptr);core::actions.applyTurnDelta=nullptr;
}

static void intentionalVerticalMovement() {
    Walker w;
    testworld::put({0,0,0},"ladder");testworld::put({0,1,0},"ladder");
    auto climb=route({0,0,0},{0,1,0},budget());
    CHECK(climb->complete && climb->edges.front().kind==PathEdge::Kind::Climb);
    w.executor.setPath(climb);CHECK(!w.tick() && w.jump());
    testworld::put({0,1,0},"air");CHECK(w.tick() && w.neutral());

    testworld::reset();auto& world=World::get();
    PathEdge portal{{1,0,0}};portal.enterPortal=true;
    testworld::put(portal.dest,"end_portal");testworld::put({1,-1,0},"lava");
    CHECK(movementClear(world,{0,1,0},portal,false));
    testworld::put(portal.dest,"air");CHECK(!movementClear(world,{0,1,0},portal,false));
    testworld::put({1,-1,0},"obsidian");testworld::put(portal.dest,"portal");testworld::put({1,1,0},"portal");
    CHECK(landingOpen(world,portal,false));
    testworld::put({1,1,0},"stone");CHECK(!landingOpen(world,portal,false));
    // Ordinary routes neither stand on a portal nor pass through one.
    for(auto id:{"portal","end_portal","end_gateway"}){
        testworld::put({1,-1,0},id);
        CHECK(!world.canWalkOn({1,-1,0})&&!world.canWalkThrough({1,-1,0}));
    }
    testworld::put({1,1,0},"light_block_15");CHECK(world.canWalkThrough({1,1,0}));

    testworld::reset();
    for (int x=-32; x<=32; ++x) for (int y=-4; y<0; ++y) testworld::put({x,y,1},"air");
    Settings::get().set("allowParkour","true");
    auto gap=route({0,0,0},{0,0,2},budget());
    CHECK(gap->complete && gap->size()==1 && gap->edges.front().jump);
    w.at(.5f,0,.5f);w.executor.setPath(gap);CHECK(!w.tick() && !w.jump());
    w.at(.5f,0,.75f);CHECK(!w.tick() && w.jump());
    testworld::put({0,-1,1},"lava");CHECK(w.tick() && w.neutral());
    auto detour=route({0,0,0},{0,0,2},budget());CHECK(!detour->complete || detour->edges.front().dest!=BlockPos{0,0,2});
    Settings::get().set("allowParkour","false");
}

static void transientTelemetryTests() {
    Walker w;
    auto path=route({0,0,0},{2,0,0},budget());
    CHECK(path&&path->complete);
    w.executor.setPath(path);
    CHECK(!w.tick()&&!w.neutral());
    w.player.facing.y=std::numeric_limits<float>::quiet_NaN();
    CHECK(!w.tick()&&w.neutral()&&w.executor.hasPath());
    w.player.facing.y=0.f;
    CHECK(!w.tick()&&!w.neutral());
    w.player.location.x=std::numeric_limits<float>::infinity();
    CHECK(!w.tick()&&w.neutral()&&w.executor.hasPath());
    CHECK(!playerFeetBlock(w.player.location));
    w.at(-.2f,64.f,12.6f);
    CHECK(playerFeetBlock(w.player.location)==BlockPos{-1,64,12});
    w.at(.5f,0,.5f);
    CHECK(!w.tick()&&!w.neutral());
}

static void eyeSurveyTests(){
    const auto first=eyeFlight({0,70,0},{12,74,0});
    const auto second=eyeFlight({100,70,-64},{100,74,-52});
    CHECK(first&&second);
    const auto side=sidewaysSurveyPoint(*first,1);
    CHECK(side&&side->x==0&&side->z==64);
    const auto otherSide=sidewaysSurveyPoint(*first,-1);
    CHECK(otherSide&&otherSide->x==0&&otherSide->z==-64);
    CHECK(!sidewaysSurveyPoint(EyeRay{29999960,0,0,-1},1));
    CHECK(!sidewaysSurveyPoint(EyeRay{0,0,0,0},1));
    const auto fix=triangulateEyes(*first,*second);
    CHECK(fix&&fix->x==100&&fix->z==0);
    const auto parallel=eyeFlight({0,70,64},{16,76,64});
    CHECK(parallel&&!triangulateEyes(*first,*parallel));
    const auto backward=eyeFlight({100,70,-64},{100,74,-76});
    CHECK(backward&&!triangulateEyes(*first,*backward));
    CHECK(!eyeFlight({0,70,0},{0,66,0}));

    CHECK(!canSpendSurveyEye(12)&&canSpendSurveyEye(13));
    const Goal surveyArea{Goal::Type::NearXZ,100,0,-50,12};
    CHECK(surveyArea.isInGoal({88,300,-38}));
    CHECK(!surveyArea.isInGoal({87,0,-38}));
    CHECK(surveyArea.heuristic({88,300,-38})==0.);
    EyeSurvey survey;
    auto capture=[&](sdk::Vec3 start,sdk::Vec3 end){
        survey.arm();CHECK(!survey.tick(start));CHECK(!survey.tick(end));
        for(int n=0;n<4;++n)CHECK(!survey.tick({}));
        return survey.tick({});
    };
    auto a=capture({0,70,0},{12,74,0});
    CHECK(a&&a->ray&&!a->estimate&&!survey.active());
    auto b=capture({100,70,-64},{100,74,-52});
    CHECK(b&&b->estimate&&b->estimate->x==100&&b->estimate->z==0);
    CHECK(survey.estimate()&&survey.estimate()->x==100);
    survey.arm();
    for(int n=0;n<239;++n)CHECK(!survey.tick({}));
    const auto timedOut=survey.tick({});
    CHECK(timedOut&&!timedOut->ray&&!survey.active());
}

static void endReconTests(){
    EndRecon observations({0,64,0});
    CHECK(observations.count()==0&&!observations.nearest());
    CHECK(!observations.observe({97,64,0}));
    CHECK(!observations.observe({std::numeric_limits<float>::quiet_NaN(),64,0}));
    CHECK(observations.observe({40,65,0}));
    CHECK(observations.observe({3,68,0}));
    CHECK(observations.count()==2&&observations.nearest()->x==3);
    CHECK(observations.nearestDistance()==5.);
    testworld::reset();
    auto& world=World::get();
    const sdk::Vec3 eye{.5f,1.5f,.5f};
    CHECK(crystalAimPoint(world,eye,{12.5f,1.f,.5f}));
    CHECK(!crystalAimPoint(world,eye,{2.5f,1.f,.5f}));
    testworld::put({6,1,0},"iron_bars");
    CHECK(!crystalAimPoint(world,eye,{12.5f,1.f,.5f}));
    testworld::reset();
    const sdk::Vec3 bowEye{.5f,1.9f,.5f},bowTarget{20.5f,1.9f,.5f};
    const auto aim=crystalBowAim(world,bowEye,bowTarget);
    CHECK(aim&&aim->x<0.f&&aim->y==-90.f);
    testworld::put({10,2,0},"stone");
    CHECK(huntSight(world,bowEye,bowTarget));
    CHECK(!crystalBowAim(world,bowEye,bowTarget));
    CHECK(!crystalBowAim(world,bowEye,{.5f,20.f,.5f}));
    testworld::reset();
    const BlockPos fountain{3,0,3};
    testworld::put(fountain,"end_gateway");
    CHECK(!nearbyEndExit(world,{0,0,0}));
    testworld::put(fountain,"end_portal");
    testworld::put({4,0,3},"end_portal");
    CHECK(!nearbyEndExit(world,{0,0,0}));
    testworld::put({3,0,2},"bedrock");
    CHECK(nearbyEndExit(world,{0,0,0})==fountain);
    CHECK(!endExitStep(world,{0,0,0}));
    const auto exit=endExitStep(world,{2,0,3});
    CHECK(exit&&exit->dest==fountain&&exit->enterPortal);
    testworld::put({3,1,3},"stone");
    CHECK(!endExitStep(world,{2,0,3}));


}

// Follows the planner the way Bot::requestPath does: a few committed steps,
// then another request from the new cell. Returns the number of requests.
static int follow(RoutePlanner& planner, BlockPos& at, const Goal& goal, const Pathfinder::Budget& b, std::size_t batch) {
    for (int requests=1; requests<=600; ++requests) {
        if (goal.isInGoal(at)) return requests;
        auto step=planner.next(at,goal,b,50);
        if (step.status==RoutePlanner::Status::Searching) continue;
        if (step.status==RoutePlanner::Status::NoRoute) return -1;
        CHECK(step.path->start==at);
        at=step.path->edges[std::min(batch,step.path->size())-1].dest;
    }
    return -2;
}

static void detourTests() {
    testworld::reset();
    // A deep U-shaped pocket open to the west: the direct way east is a dead end.
    for (int y=0; y<=3; ++y) {
        for (int z=-14; z<=14; ++z) testworld::put({10,y,z},"bedrock");
        for (int x=-14; x<=10; ++x) { testworld::put({x,y,-14},"bedrock"); testworld::put({x,y,14},"bedrock"); }
    }
    const Goal goal{Goal::Type::Block,16,0,0};
    auto b=budget(); b.maxNodes=512;
    auto shortSighted=Pathfinder::calculate({8,0,0},goal,b);
    CHECK(!shortSighted->complete); // This is the search the bot used to stop at.
    b.maxNodes=15000;
    RoutePlanner planner; BlockPos at{8,0,0};
    CHECK(follow(planner,at,goal,b,4)>0 && at==BlockPos{16,0,0});

    // An enclosed start ends quickly without a route.
    testworld::reset();
    for (int y=-1; y<=3; ++y) for (int x=-2; x<=2; ++x) for (int z=-2; z<=2; ++z)
        if (y==-1||y==3||std::abs(x)==2||std::abs(z)==2) testworld::put({x,y,z},"bedrock");
    planner.clear(); at={0,0,0};
    CHECK(planner.next(at,{Goal::Type::XZ,0,0,20},b,50).status!=RoutePlanner::Status::Searching);
}

static void reusedPlanTests() {
    testworld::reset();
    const Goal goal{Goal::Type::Block,6,0,0};
    auto b=budget(); RoutePlanner planner;
    CHECK(!planner.next({0,0,0},goal,b,50).reused);
    auto next=planner.next({2,0,0},goal,b,50);
    CHECK(next.reused && next.path->size()==4 && next.path->complete);
    testworld::put({3,0,0},"bedrock"); // A block appears on the kept route.
    next=planner.next({2,0,0},goal,b,50);
    CHECK(next.status==RoutePlanner::Status::Ready && !next.reused && next.path->edges.front().dest!=BlockPos{3,0,0});
    b.avoidEdges.push_back({{2,0,0},next.path->edges.front().dest});
    CHECK(!planner.next({2,0,0},goal,b,50).reused);

    // A dug block leaves the plan and is not requested twice.
    testworld::reset(); planner.clear(); b=budget(); b.digTerrain=true;
    for (int z=-32; z<=32; ++z) for (int y=0; y<=5; ++y) testworld::put({1,y,z},"stone");
    const Goal behind{Goal::Type::Block,2,0,0};
    auto dig=planner.next({0,0,0},behind,b,50);
    CHECK(dig.path && dig.path->edges.front().toBreak.size()==2);
    const auto cut=dig.path->edges.front().toBreak.front();
    testworld::put(cut,"air");
    dig=planner.next({0,0,0},behind,b,50);
    CHECK(dig.reused && dig.path->edges.front().toBreak.size()==1 && dig.path->edges.front().toBreak.front()!=cut);
}

static void sprintTests() {
    const auto sprinting = [] { return sdk::testFlag(sdk::testInput.mRawInputState, sdk::MoveInputFlag::SprintDown); };
    Walker w;
    auto path = route({0,0,0}, {5,0,0}, budget());
    CHECK(path && path->size() == 5);
    w.player.facing = {0, -90}; // towards +X
    w.executor.setPath(path);
    CHECK(!w.tick() && sprinting());
    w.at(1.5f,0,.5f); CHECK(!w.tick() && sprinting());
    w.at(2.5f,0,.5f); CHECK(!w.tick() && sprinting());
    // Slow down before the end so that momentum does not overshoot.
    w.at(3.5f,0,.5f); CHECK(!w.tick() && !sprinting());
    // Not sideways.
    w.at(.5f,0,.5f); w.player.facing = {0, 0}; w.executor.setPath(path);
    CHECK(!w.tick() && !sprinting());
    w.player.facing = {0, -90};
    w.executor.steer(&w.player, {1.5f,0,.5f}, true);
    CHECK(w.jump() && sdk::testInput.mMove.y > .9f);
}

static std::shared_ptr<Path> cells(BlockPos start, std::initializer_list<BlockPos> way) {
    auto path = std::make_shared<Path>(); path->start = start; path->complete = true;
    for (const auto& to : way) {
        PathEdge e; e.dest = to;
        e.kind = to.y > start.y ? PathEdge::Kind::Ascend : to.y < start.y ? PathEdge::Kind::Descend : PathEdge::Kind::Walk;
        e.jump = to.y > start.y; path->edges.push_back(e); start = to;
    }
    return path;
}
// Over open ground it runs straight to the farthest cell of the route it can reach.
static void strideTests() {
    const auto sprinting = [] { return sdk::testFlag(sdk::testInput.mRawInputState, sdk::MoveInputFlag::SprintDown); };
    const auto corner = [] { return cells({0,0,0}, {{1,0,0},{2,0,0},{3,0,0},{3,0,1},{3,0,2},{3,0,3}}); };
    const auto aim = [](Walker& w) { const auto h = w.executor.heading(); CHECK(h); return BlockPos{int(std::floor(h->x)), int(std::floor(h->y)), int(std::floor(h->z))}; };
    const BlockPos far{3,0,3}, first{3,0,0};
    {
        Walker w; w.player.facing = {0,-45}; w.executor.setPath(corner()); // The corner is open: straight across.
        CHECK(!w.tick() && sprinting() && aim(w) == far && sdk::testInput.mMove.y > .95f);
        w.at(2.1f,0,2.1f); CHECK(!w.tick() && aim(w) == far); // Cells left behind count as done.
    }
    {
        Walker w; testworld::put({2,0,2}, "stone"); testworld::put({2,0,1}, "stone"); testworld::put({2,1,2}, "stone"); testworld::put({2,1,1}, "stone");
        w.player.facing = {0,-90}; w.executor.setPath(corner()); // A wall in the corner: around it.
        CHECK(!w.tick() && aim(w) == first);
    }
    {
        Walker w; testworld::put({1,0,1}, "lava"); w.player.facing = {0,-45}; w.executor.setPath(corner()); // Never past something that burns.
        CHECK(!w.tick() && aim(w) != far);
    }
    {
        Walker w; for (int x = 3; x <= 8; ++x) testworld::put({x,0,0}, "stone"); // One up, without stopping for it.
        w.player.facing = {0,-90}; w.executor.setPath(cells({0,0,0}, {{1,0,0},{2,0,0},{3,1,0},{4,1,0},{5,1,0}}));
        CHECK(!w.tick() && sprinting() && !w.jump() && aim(w) == BlockPos{5,1,0});
        w.at(1.1f,0,.5f); w.tick(); w.at(1.4f,0,.5f); CHECK(!w.tick() && w.jump() && sprinting());
    }
    {
        Walker w; testworld::put({3,0,0}, "stone"); testworld::put({2,2,0}, "stone"); // No room above the head to jump early.
        w.player.facing = {0,-90}; w.executor.setPath(cells({0,0,0}, {{1,0,0},{2,0,0},{3,1,0}}));
        w.at(1.1f,0,.5f); w.tick(); w.at(1.4f,0,.5f); CHECK(!w.tick() && !w.jump());
    }
    {
        Walker w; Settings::get().set("runStraight", "false"); w.player.facing = {0,-45}; w.executor.setPath(corner());
        const bool cellByCell = !w.tick() && aim(w) == BlockPos{1,0,0};
        Settings::get().set("runStraight", "true"); CHECK(cellByCell);
    }
    {
        Walker w; w.executor.setPath(corner()); w.tick(); // What is near the way ahead.
        CHECK(w.executor.passes({3,0,5}, 4.f, 14) && !w.executor.passes({3,0,9}, 4.f, 14) && !w.executor.passes({3,9,3}, 4.f, 14));
    }
}

static void oreMapTests() {
    const auto choose = [](OreMap& map, BlockPos from, const char* what, bool hidden = true) {
        for (int i = 0; i < 400; ++i) { const bool all = map.look(World::get(), from, 24, 5); if (auto best = map.choose(World::get(), from, what, hidden, [](const BlockPos&) { return false; })) return *best; CHECK(!all); }
        throw std::runtime_error("the search never ends");
    };
    testworld::reset(); // Walking to an open ore beats digging for one that is closer.
    testworld::put({3,-5,0}, "iron_ore"); testworld::put({9,0,0}, "iron_ore"); testworld::put({-7,0,2}, "coal_ore");
    OreMap map;
    auto best = choose(map, {0,0,0}, "iron_ore");
    CHECK(!best.empty() && best.front() == BlockPos{9,0,0});
    CHECK(choose(map, {0,0,0}, "coal_ore") == std::vector<BlockPos>{{-7,0,2}});
    CHECK(choose(map, {0,0,0}, "diamond_ore").empty());
    testworld::put({9,0,0}, "air"); // Dug out since: it is looked at again before it is offered.
    best = choose(map, {0,0,0}, "iron_ore");
    CHECK(best.size() == 1 && best.front() == BlockPos{3,-5,0} && choose(map, {0,0,0}, "iron_ore", false).empty());
    testworld::put({3,-5,1}, "lava"); // Not beside a liquid.
    CHECK(choose(map, {0,0,0}, "iron_ore").empty());
    // The route goes to whichever of several is the shortest way.
    testworld::reset(); for (int z = -6; z <= 6; ++z) for (int y = 0; y < 3; ++y) testworld::put({3,y,z}, "bedrock");
    const auto goal = Goal::anyNear({{5,0,0},{-6,0,0}});
    const auto way = Pathfinder::calculate({0,0,0}, goal, budget());
    CHECK(way && way->complete && goal.closest(way->edges.back().dest) == BlockPos{-6,0,0});
}

static BlockScan scanFor(const std::string& target, BlockPos from, int radius) {
    BlockScan scan(from, radius);
    int calls = 0;
    while (!scan.run(World::get(), 4096, 1000, true, true,
        [&](const std::string& name, World::Class) { return World::nameMatches(name, target); },
        [](const BlockPos&) { return false; })) CHECK(++calls < 200);
    return scan;
}

static void miningSearchTests() {
    // Every cell of the cube is visited once, whatever the batch size.
    testworld::reset();
    auto none = scanFor("diamond_ore", {0,0,0}, 9);
    CHECK(none.exhausted() && none.checked() == 19*19*19 - 1 && none.take().empty());

    // An open ore a little further away is quicker than an enclosed one.
    testworld::reset();
    testworld::put({3,-4,0}, "iron_ore");
    testworld::put({7,0,0}, "iron_ore");
    auto both = scanFor("iron_ore", {0,0,0}, 24);
    CHECK(!both.exhausted() && both.hiddenMatches() == 1);
    auto order = both.take();
    CHECK(order.size() == 2 && (order[0] == BlockPos{7,0,0}));

    // A buried ore deep in rock must not cost seconds of planning.
    testworld::reset();
    for (int x = -20; x <= 20; ++x) for (int z = -20; z <= 20; ++z) for (int y = 0; y < 16; ++y)
        testworld::put({x,y,z}, y < 3 && std::abs(x) < 2 && std::abs(z) < 2 ? "air" : "stone");
    for (const BlockPos ore : {BlockPos{6,-5,3}, BlockPos{10,-8,5}, BlockPos{12,-12,-9}, BlockPos{4,6,3}}) {
        Goal goal; goal.type = Goal::Type::Near;
        goal.x = ore.x; goal.y = ore.y; goal.z = ore.z; goal.radius = 1;
        Pathfinder::Budget budget; budget.digTerrain = true; budget.greed = 4; budget.maxNodes = 4096;
        RoutePlanner planner;
        auto route = planner.next({0,0,0}, goal, budget, 1000);
        for (int i = 0; i < 2 && route.status == RoutePlanner::Status::Searching; ++i)
            route = planner.next({0,0,0}, goal, budget, 1000);
        CHECK(route.status == RoutePlanner::Status::Ready && route.nodes <= 4096 && route.path->size() >= 4);
    }
}

static void partialBlockTests() {
    for (auto [block,height] : {std::pair{"soul_sand",.875f},{"oak_slab",.5f}}) {
        Walker w;
        for (int x=0; x<=4; ++x) for (int z=-1; z<=1; ++z) testworld::put({x,-1,z},block);
        const float y=height-1;
        CHECK(standingPosition(World::get(),{.5f,y,.5f}).y==0.f);
        CHECK(standingPosition(World::get(),{9.5f,.6f,.5f}).y==.6f); // jumping over open ground
        auto path=route({0,0,0},{3,0,0},budget());
        CHECK(path->complete);
        w.executor.setPath(path);
        for (float x=.5f; x<=3.5f; x+=1) { w.at(x,y,.5f); CHECK(!w.tick()); }
        CHECK(!w.executor.hasPath() && w.neutral());
    }
}

static void blockKnowledgeTests() {
    testworld::reset();
    const auto& world=World::get();
    const BlockPos p{1,0,0};
    for (auto id : {"minecraft:red_tulip","minecraft:bush","minecraft:leaf_litter","minecraft:short_dry_grass",
                    "minecraft:wildflowers","minecraft:crimson_roots"}) {
        testworld::put(p,id);
        CHECK(world.canWalkThrough(p) && !world.canWalkOn(p));
    }
    for (auto id : {"minecraft:web","minecraft:wooden_door","minecraft:cake","minecraft:bamboo","minecraft:reeds"}) {
        testworld::put(p,id);
        CHECK(!world.canWalkThrough(p) && !world.canWalkOn(p) && world.isSolid(p)); // still minable
    }
    testworld::put(p,"minecraft:oak_trapdoor"); CHECK(world.canWalkOn(p));
    CHECK(!terrain14::disposable("reeds") && terrain14::disposable("poppy"));
    CHECK(terrain14::natural("orange_terracotta") && !terrain14::natural("orange_glazed_terracotta"));

    // Sand is footing only while something holds it up.
    testworld::put({1,-1,0},"sand"); CHECK(terrain14::fullSupport26(world,{1,-1,0}));
    testworld::put({1,-2,0},"air");  CHECK(!terrain14::fullSupport26(world,{1,-1,0}));
    testworld::reset();
    testworld::put({1,-1,0},"sand"); testworld::put(p,"water");
    CHECK(shallowWater(world,p)); // the usual river bed
}

int main() {
    try {
        endReconTests(); eyeSurveyTests(); transientTelemetryTests(); budgetAndReadTests(); waterTests(); swimTests(); liveTerrainTests(); jumpsAndTurns(); stagedTerrainActions(); intentionalVerticalMovement();
        detourTests(); sprintTests(); strideTests(); oreMapTests(); miningSearchTests(); reusedPlanTests(); partialBlockTests(); blockKnowledgeTests();
        std::cout << "navigation planner and executor: passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
