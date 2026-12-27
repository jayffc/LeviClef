// What the bot needs in the Nether: finding a fortress, keeping away from edges,
// fire and blazes, the shelter, long bridges and the way back.
#include "bot/Bunker.hpp"
#include "bot/Combat.hpp"
#include "bot/FoodSearch.hpp"
#include "bot/FortressScan.hpp"
#include "bot/InventoryProbe.hpp"
#include "bot/NetherPortal.hpp"
#include "bot/Pathfinder.hpp"
#include "bot/RoutePlanner.hpp"
#include "bot/Trail.hpp"
#include "world_fixture.hpp"
#include <iostream>
#include <stdexcept>

using namespace levibatone;
using namespace levibatone::bot;
#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(std::string(#__VA_ARGS__) + " at line " + std::to_string(__LINE__)); } while (false)

namespace {

void fill(BlockPos a, BlockPos b, const std::string& name) {
    for (int x = a.x; x <= b.x; ++x) for (int y = a.y; y <= b.y; ++y) for (int z = a.z; z <= b.z; ++z) testworld::put({x, y, z}, name);
}
// A chasm with no bottom in sight from `from` to `to`, right across the world.
void chasm(int from, int to) { fill({from, -16, -32}, {to, -1, 32}, "air"); }

Pathfinder::Budget budget(int nodes = 6000) {
    Pathfinder::Budget b;
    b.maxNodes = nodes; b.timeoutMs = b.failureTimeoutMs = 5000;
    return b;
}
int placed(const Path& path) { int n = 0; for (const auto& e : path.edges) n += int(e.toPlace.size()); return n; }

void fortressTests() {
    testworld::reset(); const auto& world = World::get();
    std::vector<FortressScan::Spot> spots;
    const auto found = [&](const FortressScan::Spot& s) { spots.push_back(s); };
    FortressScan nothing({0, 64, 0}, 1);
    CHECK(!nothing.run(world, 10, 1000, found) && !nothing.done()); // A little per tick.
    CHECK(nothing.run(world, 1 << 24, 60000, found) && nothing.done() && spots.empty());

    fill({3, 58, 3}, {15, 64, 15}, "nether_brick"); testworld::put({9, 65, 9}, "mob_spawner");
    FortressScan scan({0, 64, 0}, 1);
    CHECK(scan.run(world, 1 << 24, 60000, found) && spots.size() == 1);
    CHECK(spots[0].spawner == BlockPos{9, 65, 9} && spots[0].feet.y == 65);
    CHECK(std::max(std::abs(spots[0].feet.x - 9), std::abs(spots[0].feet.z - 9)) == 3);

    // What it notes on the way: nothing where the ground has not arrived, the walls of a bastion where they stand.
    testworld::reset(); NetherMap map; fill({0, 0, 0}, {47, 0, 15}, "bedrock"); fill({0, 127, 0}, {31, 127, 15}, "bedrock");
    fill({16, 46, 0}, {31, 80, 15}, "polished_blackstone_bricks"); spots.clear();
    FortressScan notes({8, 64, 8}, 2, &map);
    CHECK(notes.run(world, 1 << 24, 60000, found) && spots.empty() && map.known() == 2 && map.seen(0, 0) && map.seen(1, 0) && !map.seen(2, 0));
    const auto wall = notes.newBastion(); CHECK(wall && wall->x == 24 && !notes.newBastion());

    // Its bricks may be dug there, and nowhere else.
    CHECK(!terrain14::natural("nether_brick"));
    terrain14::throughFortress = true; CHECK(terrain14::natural("nether_brick_fence") && !terrain14::natural("oak_planks"));
    terrain14::throughFortress = false;
}

void fireTests() {
    testworld::reset(); const auto& world = World::get();
    const sdk::Vec3 feet{.5f, 0, .5f};
    CHECK(!combat::leaveFire(world, feet));
    testworld::put({0, 0, 0}, "fire");
    auto step = combat::leaveFire(world, feet);
    CHECK(step && !terrain14::burning(world, step->cell) && !step->jump);
    // One foot in it is enough to burn.
    CHECK(combat::leaveFire(world, {1.2f, 0, .5f}) && !combat::leaveFire(world, {1.5f, 0, .5f}));
    // Fire all around: through it to the nearest place without.
    fill({-1, 0, -1}, {1, 0, 1}, "fire"); fill({-2, 0, -2}, {-2, 1, 2}, "stone"); fill({-2, 0, -2}, {2, 1, -2}, "stone"); fill({-2, 0, 2}, {2, 1, 2}, "stone");
    step = combat::leaveFire(world, feet);
    CHECK(step && step->cell == BlockPos{1, 0, 0});
    // On the rim, with nothing below the middle of the body: back to firm ground.
    testworld::reset(); fill({-1, -8, -8}, {8, -1, 8}, "air"); fill({-1, -1, -1}, {0, -1, 1}, "stone"); testworld::put({0, 0, 0}, "fire");
    step = combat::leaveFire(world, {1.2f, 0, .5f});
    CHECK(step && world.canWalkOn({step->cell.x, step->cell.y - 1, step->cell.z}));
    // Not out of the fire into lava.
    testworld::reset(); testworld::put({0, 0, 0}, "fire");
    for (const BlockPos p : {BlockPos{1, -1, 0}, {-1, -1, 0}, {0, -1, -1}}) testworld::put(p, "lava");
    step = combat::leaveFire(world, feet);
    CHECK(step && step->cell == BlockPos{0, 0, 1});
}

void edgeTests() {
    testworld::reset(); const auto& world = World::get();
    const BlockPos here{0, 0, 0};
    CHECK(!combat::ledge(world, here) && !combat::lavaBeside(world, here));
    fill({1, -3, -2}, {2, -1, 2}, "air"); CHECK(!combat::ledge(world, here)); // Three down does no harm.
    fill({1, -8, -2}, {2, -1, 2}, "air"); CHECK(combat::ledge(world, here));
    fill({1, 0, -1}, {1, 0, 1}, "nether_brick_fence"); CHECK(!combat::ledge(world, here)); // A parapet.
    testworld::put({0, -1, 0}, "nether_brick_fence"); CHECK(combat::ledge(world, here));
    testworld::reset(); testworld::put({1, -2, 0}, "lava"); testworld::put({1, -1, 0}, "air");
    CHECK(combat::ledge(world, here) && combat::lavaBeside(world, here));
    testworld::reset(); testworld::put({3, -3, 3}, "lava"); CHECK(combat::lavaBeside(world, here));
    testworld::reset(); testworld::put({4, -1, 0}, "lava"); CHECK(!combat::lavaBeside(world, here));

    // Backing off from an enemy ends before the edge.
    testworld::reset(); chasm(2, 32);
    const sdk::Vec3 enemy{-3.f, 1.f, .5f};
    CHECK(combat::step(world, here, enemy, true)->cell.x == 1);
    const auto careful = combat::step(world, here, enemy, true, true);
    CHECK(!careful || !combat::ledge(world, careful->cell));

    // A blow throws the player four blocks: into the chasm, against a wall or onto firm ground.
    testworld::reset(); chasm(4, 32);
    CHECK(combat::thrownDown(world, here, enemy) && combat::exposed(world, here));
    CHECK(!combat::thrownDown(world, here, sdk::Vec3{4.f, 0, .5f}) && !combat::thrownDown(world, {-1, 0, 0}, enemy));
    CHECK(!combat::exposed(world, {-4, 0, 0}));
    const auto firm = combat::firmGround(world, here, enemy);
    CHECK(firm && !combat::thrownDown(world, firm->end, enemy));
    testworld::put({2, 1, 0}, "stone"); CHECK(!combat::thrownDown(world, here, enemy));
    testworld::reset(); testworld::put({3, -1, 0}, "lava"); CHECK(combat::thrownDown(world, here, enemy));
}

// Carries out what the plan asks for until nothing is left to do.
int carryOut(const World& world, const bunker::Plan& plan, bunker::Front front) {
    bool raised = false; int steps = 0;
    for (; steps < 60; ++steps) {
        const auto step = bunker::next(world, plan, raised, front);
        switch (step.job) {
        case bunker::Job::None: CHECK(!raised); return steps;
        case bunker::Job::Climb: raised = true; testworld::put(step.at, "cobblestone"); break;
        case bunker::Job::Place:
            CHECK(!world.canWalkOn(step.at) && (step.at != plan.cell) && step.at != bunker::rear(plan));
            testworld::put(step.at, "cobblestone"); break;
        case bunker::Job::Dig: if (step.at == bunker::rear(plan)) raised = false; testworld::put(step.at, "air"); break;
        case bunker::Job::Quench: testworld::put(step.at, "air"); break;
        }
    }
    throw std::runtime_error("the shelter never gets finished");
}
void bunkerTests() {
    const auto& world = World::get();
    for (int side = 0; side < 4; ++side) {
        testworld::reset();
        const bunker::Plan plan{{0, 0, 0}, side}; const auto rear = bunker::rear(plan);
        const auto shut = [&](const BlockPos& p) { return world.canWalkOn(p); };
        const auto sill = bunker::wall(plan, side, 0), shutter = bunker::wall(plan, side, 1);
        CHECK(bunker::fits(world, plan, true));
        CHECK(carryOut(world, plan, bunker::Front::Shut) > 10);
        CHECK(!bunker::wallNot(plan, shut) && shut(sill) && shut(shutter) && shut({0, 2, 0}) && shut({rear.x, 2, rear.z}));
        for (const auto& cell : {plan.cell, rear}) for (int h = 0; h < 2; ++h) CHECK(world.canWalkThrough({cell.x, h, cell.z}));
        // One opening at a time, and the old one is closed before the new one opens.
        CHECK(carryOut(world, plan, bunker::Front::Window) == 1 && shut(sill) && !shut(shutter));
        const auto first = bunker::next(world, plan, false, bunker::Front::Slot);
        CHECK(first.job == bunker::Job::Place && first.at == shutter);
        CHECK(carryOut(world, plan, bunker::Front::Slot) == 2 && !shut(sill) && shut(shutter));
        CHECK(carryOut(world, plan, bunker::Front::Open) == 1 && !shut(sill) && !shut(shutter));
        CHECK(carryOut(world, plan, bunker::Front::Back) == 4 && shut(sill) && shut(shutter) && !shut(bunker::beside(rear, side ^ 1)));
        CHECK(carryOut(world, plan, bunker::Front::Shut) == 2);
        // Fire inside goes out before anything else.
        testworld::put(rear, "fire");
        const auto quench = bunker::next(world, plan, false, bunker::Front::Shut);
        CHECK(quench.job == bunker::Job::Quench && quench.at == rear);
    }
    const bunker::Plan plan{{0, 0, 0}, 0};
    testworld::reset(); testworld::put({0, -1, 0}, "soul_sand"); CHECK(!bunker::fits(world, plan, false)); // Eyes too low for the window.
    testworld::reset(); testworld::put({-1, -1, 0}, "air"); CHECK(!bunker::fits(world, plan, false));
    testworld::reset(); testworld::put({2, 1, 0}, "stone"); CHECK(!bunker::fits(world, plan, false)); // Nothing to be seen from it.
    testworld::reset(); testworld::put({3, -1, 0}, "air"); CHECK(bunker::fits(world, plan, false) && !bunker::fits(world, plan, true)); // What drops there is lost.
    // Among rocks most of it stands already.
    testworld::reset(); const int open = carryOut(world, plan, bunker::Front::Shut);
    testworld::reset(); fill({-3, 0, -2}, {1, 3, 2}, "stone"); fill({-1, 0, 0}, {5, 1, 0}, "air");
    CHECK(bunker::fits(world, plan, true) && carryOut(world, plan, bunker::Front::Shut) < open / 2);
}

void trailTests() {
    Trail trail; CHECK(trail.empty() && !trail.back(0));
    trail.start({0, 64, 0});
    for (int x = 1; x <= 100; ++x) trail.mark({x, 64, 0});
    CHECK(trail.size() == 9 && trail.origin() == BlockPos{0, 64, 0});
    CHECK(trail.back(2) == BlockPos{72, 64, 0} && !trail.back(8));
    // A walk around a hill and back to where it began was no part of the way.
    for (int z = 1; z <= 40; ++z) trail.mark({100, 64, z});
    CHECK(trail.size() > 10);
    for (int z = 40; z >= 0; --z) trail.mark({94, 64, z});
    CHECK(trail.size() == 9);
    // Up a shaft counts, a jump across the world begins anew.
    for (int y = 64; y <= 90; ++y) trail.mark({96, y, 0});
    CHECK(trail.size() == 11);
    trail.mark({5000, 64, 0}); CHECK(trail.size() == 1 && trail.origin() == BlockPos{5000, 64, 0});
}

// Where to look for a fortress, by how the game lays them out.
void mapTests() {
    constexpr int view = 160;
    NetherMap map; const BlockPos home{8, 64, 8};
    const auto look = [&](const BlockPos& at) { for (int x = -10; x <= 10; ++x) for (int z = -10; z <= 10; ++z) map.mark((at.x >> 4) + x, (at.z >> 4) + z); };
    CHECK(map.worth(home, view) > 0); look(home); CHECK(map.worth(home, view) == 0 && map.known() == 441 && map.seen(-10, 10) && !map.seen(11, 0));
    // A seam between two squares has nothing to find; the walls that reach into it rule nothing out.
    CHECK(!map.bastion(-2, 5) && !map.bastion(5, 27));
    // A bastion rules out its whole square, and is news once.
    const BlockPos east{20 * 16, 64, 20 * 16}; CHECK(map.worth(east, 32) > 0);
    CHECK(map.bastion(25, 3) && !map.bastion(4, 25) && map.worth(east, 32) == 0);
    // Every place is new ground, not far from the last one, and most of the surroundings are seen.
    BlockPos here = home; std::vector<BlockPos> refused; double way = 0;
    for (int n = 0; n < 40; ++n) {
        const auto to = map.next(here, home, view, refused);
        CHECK(to && map.worth(*to, view) > 0 && (*to == here || map.next(here, home, view, {*to}) != to));
        way += std::hypot(double(to->x - here.x), double(to->z - here.z)); here = *to; look(here);
    }
    int open = 0, all = 0;
    for (int x = -30; x < 30; ++x) for (int z = -30; z < 30; ++z) if (((x + 30) % 30) < 26 && ((z + 30) % 30) < 26) { ++all; open += !map.seen(x, z); }
    CHECK(open * 2 < all);
    CHECK(way / 40 < 400);
    // One that was found before is gone back to, and what cannot be seen there does not hold for ever.
    map.clear(); CHECK(!map.known()); map.fortress({400, 64, 0}); map.fortress({430, 66, 40}); CHECK(map.fortresses().size() == 1);
    const auto back = map.next(home, home, view, {}); CHECK(back && back->x > 150 && std::abs(back->z) < 160);
    CHECK(map.next(home, home, view, {*back}) != back);
}

void searchTests() {
    for (int h = 0; h < 8; ++h) CHECK(headingTo({5, 0, 5}, {5 + 10 * kHeadings[h][0], 0, 5 + 10 * kHeadings[h][1]}) == h);
    testworld::reset(); const auto& world = World::get();
    CHECK(netherLoaded(world, {0, 60, 0}) == 0);
    fill({-32, 0, -32}, {32, 0, 32}, "bedrock"); // As far as the test world goes.
    CHECK(netherLoaded(world, {0, 60, 0}) == 32 && netherLoaded(world, {0, 60, 0}, 16) == 16 && netherLoaded(world, {10, 60, 0}) == 16);
    testworld::reset();
    CHECK(!cavernFloor(world, 5, 60, 5)); // The only ground is below the lava sea.
    testworld::put({5, 40, 5}, "netherrack"); CHECK(cavernFloor(world, 5, 60, 5) == BlockPos{5, 40, 5});
    testworld::put({5, 43, 5}, "netherrack"); CHECK(cavernFloor(world, 5, 41, 5) == BlockPos{5, 43, 5}); // Too low below it.
    // Towards the one side where there is a floor to walk to, unless blazes live there.
    testworld::reset(); testworld::put({32, 40, 0}, "netherrack");
    const BlockPos feet{0, 41, 0};
    const auto step = nextSearchStep(world, feet, 0, {}, false);
    CHECK(step.heading == 6 && step.goal.type == Goal::Type::Near && step.goal.y == 41);
    CHECK(nextSearchStep(world, feet, 0, {}, false, {{{32, 41, 0}, 24, 0}}).heading != 6);
}

void portalTests() {
    const netherportal::Frame frame{{0, 0, 0}, true};
    const auto cells = netherportal::thresholds(frame);
    CHECK(cells.size() == 8);
    for (const BlockPos p : {BlockPos{1, 1, 1}, {2, 1, -1}, {1, 0, -1}, {2, 0, 1}}) CHECK(std::find(cells.begin(), cells.end(), p) != cells.end());
}

void routeTests() {
    testworld::reset();
    const BlockPos start{0, 0, 0};
    auto path = Pathfinder::calculate(start, {Goal::Type::Away, 5, 0, 0, 10}, budget());
    CHECK(path->complete && std::hypot(path->edges.back().dest.x - 5., path->edges.back().dest.z) >= 10);

    // Around a place to keep away from, and out of it the short way.
    auto b = budget(); b.shun = {{{0, 0, 0}, 6, 20}};
    const auto inside = [](const BlockPos& p) { return std::hypot(double(p.x), double(p.z)) < 6; };
    path = Pathfinder::calculate({-12, 0, 0}, {Goal::Type::Block, 12, 0, 0}, b);
    CHECK(path->complete && std::none_of(path->edges.begin(), path->edges.end(), [&](const PathEdge& e) { return inside(e.dest); }));
    path = Pathfinder::calculate({-3, 0, 0}, {Goal::Type::Block, 12, 0, 0}, b);
    CHECK(path->complete && std::count_if(path->edges.begin(), path->edges.end(), [&](const PathEdge& e) { return inside(e.dest); }) <= 4);

    // Not along the edge of a cliff when there is room beside it.
    fill({-32, -16, 1}, {32, -1, 32}, "air");
    const auto onEdge = [](const Path& p) { return std::count_if(p.edges.begin(), p.edges.end(), [](const PathEdge& e) { return e.dest.z == 0; }); };
    b = budget(); path = Pathfinder::calculate({-10, 0, 0}, {Goal::Type::Block, 10, 0, 0}, b);
    CHECK(path->complete && onEdge(*path) == 20);
    b.ledges = 6; path = Pathfinder::calculate({-10, 0, 0}, {Goal::Type::Block, 10, 0, 0}, b);
    CHECK(path->complete && onEdge(*path) <= 2);

    // A whole bridge in one plan: only where it was allowed, and only with blocks enough for it.
    testworld::reset(); chasm(1, 7);
    b = budget(); b.bridgeTerrain = true;
    const Goal across{Goal::Type::Block, 8, 0, 0};
    CHECK(!Pathfinder::calculate(start, across, b)->complete);
    b.deepBridges = true; path = Pathfinder::calculate(start, across, b);
    CHECK(path->complete && path->size() == 8 && placed(*path) == 7);
    b.blocks = 6; CHECK(!Pathfinder::calculate(start, across, b)->complete);
    b.blocks = 7; CHECK(Pathfinder::calculate(start, across, b)->complete);

    // And a staircase onto a cliff.
    testworld::reset(); fill({8, 0, -32}, {20, 4, 32}, "bedrock");
    b = budget(); b.bridgeTerrain = true;
    path = Pathfinder::calculate(start, {Goal::Type::Block, 8, 5, 0}, b);
    CHECK(path->complete && path->edges.back().dest == BlockPos{8, 5, 0} && placed(*path) >= 4);
}

void mealTests() {
    v13::Snapshot bag; bag.size = 36;
    const char* kit[] = {"iron_pickaxe", "iron_sword", "cobblestone", "netherrack", "shield", "flint_and_steel", "torch", "crafting_table", "blaze_rod"};
    for (int i = 0; i < 9; ++i) bag.slots[i] = {kit[i], 1};
    bag.slots[2].count = 64; bag.slots[3].count = 12;
    CHECK(v13::mealSpare(bag) == "netherrack"); // The smaller pile of blocks.
    bag.slots[3] = {"furnace", 1}; CHECK(v13::mealSpare(bag).empty()); // Nothing to spare.
    { auto more = bag; more.slots[8] = more.slots[3] = {"cobblestone", 64}; CHECK(v13::mealSpare(more) == "cobblestone"); } // A second stack of the same.
    bag.slots[5] = {"oak_log", 9}; CHECK(v13::mealSpare(bag) == "oak_log");
    bag.slots[7] = {"poppy", 1}; CHECK(v13::mealSpare(bag) == "poppy");
}

}

int main() {
    try {
        fortressTests(); fireTests(); edgeTests(); bunkerTests(); trailTests(); searchTests(); mapTests(); portalTests(); routeTests(); mealTests();
        std::cout << "fortress, shelter, edges and the way back: passed\n";
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
