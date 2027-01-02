// Runs the complete bot in the simulated game and checks what a player would
// see: does it arrive, mine, collect, build, survive, and how long it takes.
//   bot_sim              all scenarios
//   bot_sim name...      some of them, with the bot's messages
//   SIM_LAG=2 bot_sim    buttons reach the game two ticks late
#include "sim/Game.hpp"
#include "sim/Plan.hpp"
#include "sim/Stronghold.hpp"
#include "bot/Bot.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

using namespace sim;
using levibatone::bot::Bot;

#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(std::string(#__VA_ARGS__) + " at line " + std::to_string(__LINE__)); } while (false)

namespace {

using Body_ = std::function<void(Game&)>;
std::vector<std::pair<std::string, Body_>>& scenarios() { static std::vector<std::pair<std::string, Body_>> all; return all; }
struct Add { Add(const char* name, Body_ body) { scenarios().push_back({name, std::move(body)}); } };
#define SCENARIO(name) static void name(Game& g); static const Add add_##name{#name, name}; static void name(Game& g)

constexpr int Ground = 64; // Feet height on the flat world.

bool idle() { return Bot::get().mode() == Bot::Mode::Idle; }
bool atXZ(const Game& g, int x, int z, int off = 0) { return std::abs(g.feet().x - x) <= off && std::abs(g.feet().z - z) <= off; }
// Runs until the task ends and fails when it takes longer than expected.
void finish(Game& g, double seconds) {
    g.run(.2, [] { return false; });
    if (!g.run(seconds, idle)) throw std::runtime_error("still busy after " + std::to_string(int(seconds)) + " s");
}
void unharmed(const Game& g) { if (!g.damage.empty()) throw std::runtime_error("took damage: " + g.damage.front()); }

// ----- Walking -----

SCENARIO(goto_flat) {
    g.command("goto 40 64 12");
    finish(g, 11);
    CHECK(atXZ(g, 40, 12)); unharmed(g);
}
SCENARIO(goto_straight) {
    g.command("goto 60 64 0");
    finish(g, 14); // 60 blocks take 14 s at a walk and 11 s at a sprint.
    CHECK(atXZ(g, 60, 0)); unharmed(g);
}
SCENARIO(goto_far) {
    g.command("goto 200 -150");
    finish(g, 75);
    CHECK(atXZ(g, 200, -150, 1)); unharmed(g);
}
SCENARIO(goto_around_wall) {
    g.fill({10, 64, -25}, {10, 67, 25}, "bedrock");
    g.command("goto 20 64 0");
    finish(g, 30);
    CHECK(atXZ(g, 20, 0)); unharmed(g);
}
SCENARIO(goto_pocket) { // The straight line leads into a dead end.
    g.fill({12, 64, -8}, {12, 67, 8}, "bedrock");
    g.fill({2, 64, -8}, {12, 67, -8}, "bedrock");
    g.fill({2, 64, 8}, {12, 67, 8}, "bedrock");
    g.command("goto 20 64 0");
    finish(g, 40);
    CHECK(atXZ(g, 20, 0)); unharmed(g);
}
SCENARIO(goto_stairs) {
    for (int i = 0; i < 12; ++i) g.fill({5 + i, 64, -3}, {5 + i, 64 + i, 3}, "stone");
    g.fill({17, 64, -3}, {30, 75, 3}, "stone");
    g.command("goto 25 76 0");
    finish(g, 25);
    CHECK(g.feet().y == 76); unharmed(g);
}
SCENARIO(goto_down_hill) {
    for (int i = 0; i < 10; ++i) g.fill({-30, 64, -30}, {30 - 3 * i, 64 + i, 30}, "dirt");
    g.place(-10.5, 74, .5);
    g.command("goto 40 64 0");
    finish(g, 30);
    CHECK(atXZ(g, 40, 0)); unharmed(g);
}
SCENARIO(goto_slabs) {
    for (int x = 3; x < 20; x += 3) g.fill({x, 64, -20}, {x, 64, 20}, "smooth_stone_slab");
    g.command("goto 25 64 0");
    finish(g, 15);
    CHECK(atXZ(g, 25, 0)); unharmed(g);
}
SCENARIO(goto_soul_sand) {
    g.fill({3, 63, -20}, {15, 63, 20}, "soul_sand");
    g.command("goto 20 64 0");
    finish(g, 30);
    CHECK(atXZ(g, 20, 0)); unharmed(g);
}
SCENARIO(goto_puddle) {
    g.fill({5, 63, -30}, {8, 63, 30}, "water");
    g.command("goto 15 64 0");
    finish(g, 20);
    CHECK(atXZ(g, 15, 0)); unharmed(g);
}
SCENARIO(goto_lake) { // Two blocks deep and too wide to wade.
    g.fill({5, 62, -12}, {14, 63, 12}, "water");
    g.command("goto 25 64 0");
    finish(g, 35);
    CHECK(atXZ(g, 25, 0)); unharmed(g);
}
SCENARIO(goto_lava_field) {
    for (int x = 4; x < 20; x += 3) for (int z = -20; z < 20; z += 4) g.put({x, 63, z + x % 4}, "lava");
    g.command("goto 25 64 0");
    finish(g, 25);
    CHECK(atXZ(g, 25, 0)); unharmed(g);
}
SCENARIO(goto_doorway) {
    g.fill({8, 64, -20}, {8, 67, 20}, "bedrock");
    g.fill({8, 64, 7}, {8, 65, 7}, "air");
    g.command("goto 15 64 0");
    finish(g, 20);
    CHECK(atXZ(g, 15, 0)); unharmed(g);
}
SCENARIO(goto_forest) {
    for (int x = 4; x < 30; x += 4) for (int z = -16; z < 16; z += 5) {
        g.fill({x - 2, 67, z - 2}, {x + 2, 69, z + 2}, "oak_leaves");
        g.fill({x, 64, z}, {x, 68, z}, "oak_log");
    }
    g.command("goto 35 64 3");
    finish(g, 20);
    CHECK(atXZ(g, 35, 3)); unharmed(g);
}
SCENARIO(goto_tunnel_dig) { // A hill in the way; digging through is allowed.
    g.fill({6, 64, -40}, {9, 90, 40}, "dirt");
    g.command("goto 16 64 0");
    finish(g, 60);
    CHECK(atXZ(g, 16, 0)); unharmed(g);
}
SCENARIO(goto_through_gravel) { // What is above comes down several times.
    g.fill({-12, 60, -12}, {16, 63, 12}, "bedrock"); g.fill({4, 64, -12}, {16, 76, 12}, "bedrock");
    g.fill({4, 64, -1}, {16, 69, 1}, "stone");
    g.fill({7, 64, -1}, {13, 68, 1}, "gravel");
    g.fill({-12, 64, -12}, {3, 76, -12}, "bedrock"); g.fill({-12, 64, 12}, {3, 76, 12}, "bedrock"); g.fill({-12, 64, -12}, {-12, 76, 12}, "bedrock");
    g.give("stone_pickaxe"); g.give("stone_shovel");
    g.command("goto 19 64 0");
    finish(g, 150);
    CHECK(atXZ(g, 19, 0) && g.mined >= 20); unharmed(g); // Through the hill, not around it.
}
SCENARIO(mine_from_sand_pit) { // Shut in by sand: every way out is below more of it.
    g.fill({-8, 64, -8}, {8, 67, 8}, "sand"); g.fill({0, 64, 0}, {0, 67, 0}, "air");
    g.fill({4, 64, 0}, {4, 64, 2}, "iron_ore");
    g.give("stone_pickaxe");
    g.command("mine iron_ore 3");
    finish(g, 150);
    CHECK(g.count("raw_iron") >= 3); unharmed(g);
}
SCENARIO(mine_below_gravel) { // It comes down on the player's head, one after the other.
    g.fill({-12, 60, -12}, {16, 63, 12}, "bedrock"); g.fill({1, 64, -12}, {16, 76, 12}, "bedrock"); g.fill({-12, 64, -12}, {0, 76, -1}, "bedrock");
    g.fill({-12, 64, 1}, {0, 76, 12}, "bedrock"); g.fill({-12, 64, 0}, {-1, 76, 0}, "bedrock");
    g.fill({0, 64, 0}, {0, 65, 0}, "air"); g.fill({0, 66, 0}, {0, 67, 0}, "iron_ore"); g.fill({0, 68, 0}, {0, 71, 0}, "gravel");
    g.fill({0, 72, 0}, {0, 72, 0}, "bedrock");
    g.give("stone_pickaxe");
    g.command("mine iron_ore 2");
    finish(g, 60);
    CHECK(g.count("raw_iron") == 2); CHECK(g.health >= 12);
}
SCENARIO(goto_unreachable) { // Must give up with a message instead of running forever.
    g.fill({20, 60, -3}, {26, 70, 3}, "bedrock");
    g.fill({22, 64, -1}, {24, 66, 1}, "air");
    g.command("goto 23 64 0");
    finish(g, 60);
    unharmed(g);
}
// A river without end, six blocks deep.
static void river(Game& g, int from, int to) { g.fill({from, 58, -90}, {to, 63, 90}, "water"); }
SCENARIO(swims_across_river) {
    river(g, 6, 15);
    g.command("goto 30 64 0");
    finish(g, 25);
    CHECK(atXZ(g, 30, 0)); unharmed(g);
}
// ----- Running water -----
static void settle(Game& g, double seconds = 12) { g.run(seconds, [] { return false; }); }
SCENARIO(wades_a_stream) { // It runs along z, across the way.
    g.fill({5, 63, -3}, {8, 63, 24}, "air"); g.fill({5, 63, -3}, {8, 63, -3}, "water");
    for (int x = 5; x <= 8; ++x) g.update({x, 63, -3}, 1);
    settle(g); g.command("goto 15 64 0");
    finish(g, 20);
    CHECK(atXZ(g, 15, 0)); unharmed(g);
}
SCENARIO(up_a_stream) { // One block wide, no way around, and it runs towards the player.
    g.fill({3, 63, -2}, {24, 68, 2}, "bedrock"); g.fill({3, 64, 0}, {24, 65, 0}, "air");
    g.put({12, 64, 0}, "water"); g.update({12, 64, 0}, 1);
    settle(g); g.command("goto 22 64 0");
    finish(g, 40);
    CHECK(atXZ(g, 22, 0)); unharmed(g);
}
SCENARIO(out_of_a_waterfall) { // Under the fall, in the pool that it fills.
    g.fill({-6, 64, -6}, {6, 72, 6}, "stone"); g.fill({-3, 64, -3}, {3, 72, 3}, "air");
    g.fill({-3, 62, -3}, {3, 63, 3}, "air"); g.put({0, 72, -3}, "water"); g.update({0, 72, -3}, 1);
    settle(g, 20); g.place(.5, 63, -1.5); g.give("stone_pickaxe"); g.command("goto 30 64 0");
    finish(g, 90);
    CHECK(atXZ(g, 30, 0)); unharmed(g);
}
SCENARIO(mines_beside_a_spring) { // Water runs out of the wall over the floor of a cave; the ore is behind it.
    g.fill({-8, 64, -8}, {20, 72, 8}, "stone"); g.fill({-5, 64, -3}, {8, 67, 3}, "air");
    g.put({8, 66, 0}, "water"); g.update({8, 66, 0}, 1);
    for (int z = -2; z <= 2; ++z) g.put({9, 65, z}, "coal_ore");
    settle(g, 20); g.give("stone_pickaxe"); g.give("cobblestone", 32); g.command("mine coal_ore 5");
    CHECK(g.run(60, [&] { return g.count("coal") >= 4; })); unharmed(g); // The fifth holds back the spring.
}
SCENARIO(water_named_flowing) { // The game's other name for water: standing in it, shallow and deep, all the way across.
    g.fill({-2, 63, -20}, {8, 63, 20}, "flowing_water"); g.fill({9, 60, -20}, {15, 63, 20}, "flowing_water");
    g.place(.5, 63, .5); g.command("goto 22 64 0");
    finish(g, 40); CHECK(atXZ(g, 22, 0)); unharmed(g);
}
SCENARIO(down_a_river_with_falls) { // Steps of water, each with its own current.
    for (int i = 0; i < 4; ++i) { g.fill({4 + i * 6, 62 - i, -6}, {9 + i * 6, 70, 6}, "air"); g.fill({4 + i * 6, 62 - i, -6}, {9 + i * 6, 62 - i, 6}, "stone"); }
    for (int z = -3; z <= 3; ++z) { g.put({4, 63, z}, "water"); g.update({4, 63, z}, 1); }
    settle(g, 30); g.give("stone_pickaxe"); g.command("goto 27 60 0");
    finish(g, 60); CHECK(atXZ(g, 27, 0)); g.command("goto 0 64 0"); finish(g, 60); CHECK(atXZ(g, 0, 0)); unharmed(g);
}
// ----- Spear -----
static void besieged(Game& g, bool spear) {
    g.fill({2, 63, -4}, {10, 63, 4}, "stone"); for (int z = -4; z <= 4; ++z) g.put({5, 64, z}, "coal_ore");
    g.give("stone_pickaxe"); g.give("stone_sword"); if (spear) g.give("stone_spear");
    g.command("mine coal_ore 9");
    for (int i = 0; i < 6; ++i) { g.run(6, [] { return false; }); g.spawn(Zombie, {g.body.at.x + 7, 64, g.body.at.z + (i % 2 ? 5 : -5)}, 20); }
    g.run(40, [&] { return g.count("coal") >= 9; });
}
SCENARIO(spear_keeps_zombies_off) {
    besieged(g, true);
    CHECK(g.jabs >= 4); CHECK(g.health >= 14); CHECK(g.count("coal") >= 9);
}
SCENARIO(sword_against_zombies) { besieged(g, false); CHECK(g.jabs == 0); CHECK(g.health >= 11); }
SCENARIO(spear_that_does_nothing) { // Whatever the reason: it goes back to the sword.
    g.dullSpear = true; besieged(g, true); CHECK(g.health > 0); CHECK(g.said("back to the sword")); CHECK(g.strikes > 0);
}
SCENARIO(makes_a_spear_along_the_way) {
    g.give("stone_pickaxe"); g.give("stone_sword"); g.give("cobblestone", 40); g.give("stick", 12); g.give("oak_planks", 20); g.give("crafting_table"); g.give("iron_ingot", 60); g.give("cooked_beef", 40);
    g.command("supply nether_prep 1");
    CHECK(g.run(60, [&] { return g.count("stone_spear") >= 1; }));
}
SCENARIO(no_recipe_for_a_spear) { // An older game: on without it.
    g.unknownRecipes.insert("stone_spear");
    g.give("stone_pickaxe"); g.give("stone_sword"); g.give("cobblestone", 40); g.give("stick", 12); g.give("oak_planks", 20); g.give("crafting_table"); g.give("iron_ingot", 60); g.give("cooked_beef", 40);
    g.command("supply nether_prep 1");
    CHECK(g.run(120, [&] { return g.count("iron_chestplate") + g.count("shield") + g.count("iron_sword") >= 2; }));
}
SCENARIO(does_not_wall_itself_in_with_furnaces) { // Down in a shaft one block wide, with everything to be made.
    g.fill({0, 44, 0}, {0, 63, 0}, "air"); g.place(.5, 44, .5);
    g.give("stone_pickaxe"); g.give("stone_sword"); g.give("raw_iron", 40); g.give("coal", 16); g.give("cobblestone", 64); g.give("oak_planks", 32); g.give("stick", 8); g.give("cooked_beef", 40);
    g.command("supply iron_chestplate 1"); CHECK(g.run(200, [&] { return g.count("iron_chestplate") >= 1; }));
    g.run(6, [] { return false; }); g.command("goto 20 44 0"); CHECK(g.run(90, [&] { return atXZ(g, 20, 0); }));
}
SCENARIO(looks_for_ore_straight_on) { // None far and wide: into new ground with every leg.
    g.give("stone_pickaxe"); g.command("mine gravel 1");
    double farthest = 0;
    g.run(120, [&] { farthest = std::max(farthest, std::hypot(g.body.at.x, g.body.at.z)); return farthest > 170; });
    CHECK(farthest > 170);
}
static void fillBag(Game& g);
SCENARIO(sword_breaks_on_an_enderman) { // It hits back hard, and does not wait for another sword.
    g.give("iron_sword"); g.give("stone_axe"); g.give("stone_pickaxe"); g.give("cooked_beef", 16); g.give("cobblestone", 32);
    for (const char* end : {"helmet", "chestplate", "leggings", "boots"}) g.give(std::string("iron_") + end);
    g.wear(246); g.spawn(Enderman, {8.5, 64, .5}, 40); g.command("hunt ender_pearl 1");
    g.run(60, [&] { return g.near(64, Enderman).empty(); });
    CHECK(g.health >= 8); CHECK(g.near(64, Enderman).empty());
}
SCENARIO(runs_from_archers_unarmed) { // As after a death: nothing in the hands, and two of them shoot.
    for (int x = -6; x <= 6; x += 4) g.fill({x, 64, -20}, {x, 66, -20}, "oak_log");
    g.spawn(Skeleton, {.5, 64, 11.5}, 20); g.spawn(Skeleton, {4.5, 64, 12.5}, 20); g.command("mine oak_log 6");
    g.run(60, [] { return false; }); CHECK(g.said("running")); CHECK(g.health >= 6);
}
SCENARIO(runs_again_after_a_flight_that_failed) { // Shut in with them at first; then a way opens.
    g.fill({-4, 63, -4}, {4, 67, 4}, "bedrock"); g.fill({-3, 64, -3}, {3, 66, 3}, "air");
    g.give("wooden_pickaxe"); g.command("goto 60 64 0"); g.health = 9; g.hunger = 10;
    g.spawn(Zombie, {2.5, 64, 2.5}, 20); g.spawn(Zombie, {-1.5, 64, 2.5}, 20);
    CHECK(g.run(30, [&] { g.health = std::max(g.health, 9.); return g.said("No way to run from here"); }));
    g.fill({4, 64, -2}, {4, 66, 2}, "air"); g.health = 9;
    CHECK(g.run(40, [&] { g.health = std::max(g.health, 7.); return std::abs(g.body.at.x) > 14; }));
}
SCENARIO(fights_before_it_tidies_up) { // A full bag, armor to put on, and an archer that shoots.
    fillBag(g); g.slots[0] = {"iron_sword", 1}; g.slots[1] = {"stone_pickaxe", 1}; g.slots[20] = {"iron_chestplate", 1}; g.slots[21] = {"iron_helmet", 1}; g.slots[22] = {"diamond_sword", 1};
    g.spawn(Skeleton, {9.5, 64, .5}, 20); g.command("supply end_prep 1");
    g.run(25, [&] { return g.near(64, Skeleton).empty(); }); CHECK(g.near(64, Skeleton).empty()); CHECK(g.health >= 10);
}
SCENARIO(gets_flint_out_of_the_same_gravel) { // There is no more of it far and wide.
    g.give("stone_pickaxe"); g.give("stone_shovel"); g.give("feather", 6); g.give("stick", 8); g.give("crafting_table"); g.give("cooked_beef", 8);
    for (int x = 4; x < 7; ++x) for (int z = 0; z < 3; ++z) g.put({x, 63, z}, "gravel");
    g.command("supply arrow 20");
    CHECK(g.run(150, [&] { return g.count("arrow") >= 20; })); CHECK(std::abs(g.body.at.x) < 30);
}
SCENARIO(takes_a_pearl_along_on_another_hunt) { // One stands by the way to the cows.
    for (const char* item : {"iron_helmet", "iron_chestplate", "iron_leggings", "iron_boots", "shield", "iron_sword", "bucket", "flint_and_steel"}) g.give(item);
    g.give("golden_boots"); for (int i = 0; i < 3; ++i) g.give("diamond_pickaxe");
    g.give("obsidian", 14); g.give("cobblestone", 64); g.give("cobblestone", 64); g.give("iron_ingot", 6); g.give("oak_log", 8); g.give("coal", 16); g.give("cooked_beef", 6);
    for (int i = 0; i < 6; ++i) g.spawn(Enderman, {9.5 + 2 * i, 64, 5.5}, 40);
    g.command("endprep"); CHECK(g.run(200, [&] { return g.count("ender_pearl") >= 1; })); CHECK(g.dimension == 0);
}
SCENARIO(cooks_every_kind_of_meat_at_once) {
    g.give("stone_pickaxe"); g.give("stone_sword"); g.give("furnace", 4); g.give("coal", 16); g.give("cobblestone", 32);
    g.give("beef", 16); g.give("mutton", 8); g.give("chicken", 8);
    g.command("food 32"); CHECK(g.run(120, [&] { return g.said("food reserve ready"); }));
    CHECK(g.count("cooked_beef") == 16 && g.count("cooked_mutton") == 8 && g.count("cooked_chicken") == 8);
}
SCENARIO(leaves_an_enderman_by_the_lava_alone) { // It hits hard, and this is not what the hunt is for.
    for (const char* item : {"iron_helmet", "iron_chestplate", "iron_leggings", "iron_boots", "shield", "iron_sword", "bucket", "flint_and_steel"}) g.give(item);
    g.give("golden_boots"); for (int i = 0; i < 3; ++i) g.give("diamond_pickaxe");
    g.give("obsidian", 14); g.give("cobblestone", 64); g.give("cobblestone", 64); g.give("iron_ingot", 6); g.give("oak_log", 8); g.give("coal", 16); g.give("cooked_beef", 6);
    g.fill({4, 63, 8}, {28, 63, 14}, "lava"); g.spawn(Enderman, {12.5, 64, 5.5}, 40);
    g.command("endprep"); CHECK(g.run(60, [&] { return g.said("Hunt: none in sight"); })); g.run(8, [] { return false; });
    CHECK(g.count("ender_pearl") == 0); CHECK(g.health == 20);
}
SCENARIO(gets_flint_when_asked_for_it) { // With gravel in the bag there is nothing to look for.
    g.give("wooden_shovel"); g.give("gravel", 3); g.command("supply flint 2");
    CHECK(g.run(90, [&] { return g.count("flint") >= 2; })); CHECK(std::hypot(g.body.at.x, g.body.at.z) < 4);
}
SCENARIO(three_diamond_pickaxes) {
    g.give("iron_pickaxe"); g.give("iron_pickaxe"); for (const char* item : {"iron_sword", "shield", "iron_helmet", "iron_chestplate", "iron_leggings", "iron_boots", "bucket", "flint_and_steel", "golden_boots", "crafting_table"}) g.give(item);
    g.give("iron_sword"); g.give("oak_log", 16); g.give("stick", 8); g.give("cooked_beef", 40); g.give("cobblestone", 64); g.give("iron_ingot", 8);
    for (int x = 4; x < 7; ++x) for (int z = 0; z < 3; ++z) g.put({x, 63, z}, "diamond_ore");
    g.command("supply nether_prep 1");
    CHECK(g.run(180, [&] { return g.count("diamond_pickaxe") >= 3; })); CHECK(g.run(60, [&] { return g.said("Nether supplies ready"); }));
}
SCENARIO(archer_on_a_pillar) { // On a pillar behind a wall that hides the player for a moment: no peeping out again and again.
    g.fill({14, 64, -1}, {16, 69, 1}, "bedrock"); g.fill({4, 64, -9}, {4, 66, -7}, "stone");
    g.spawn(Skeleton, {15.5, 70, .5}, 20);
    g.give("stone_pickaxe"); g.give("stone_sword"); for (int x = 0; x < 12; ++x) g.put({x, 63, 3}, "coal_ore");
    g.command("mine coal_ore 6");
    g.run(90, [&] { return g.count("coal") >= 6; }); CHECK(g.health >= 6);
}
SCENARIO(swims_to_low_bank) { // The far bank is too high except in one place.
    river(g, 6, 12);
    g.fill({13, 64, -90}, {13, 65, 90}, "stone");
    g.fill({13, 64, 14}, {13, 65, 15}, "air");
    g.command("set v14Dig false"); g.command("goto 30 64 0");
    finish(g, 40);
    CHECK(atXZ(g, 30, 0)); unharmed(g);
}
SCENARIO(walks_over_bridge) { // No swim for a few steps saved.
    river(g, 6, 15);
    g.fill({6, 63, 5}, {15, 63, 6}, "stone");
    g.command("goto 30 64 0");
    finish(g, 15);
    CHECK(atXZ(g, 30, 0)); unharmed(g);
}
SCENARIO(goto_middle_of_lake) { // Arrives, then does not drown.
    g.fill({6, 55, -15}, {36, 63, 15}, "water");
    g.command("goto 20 0");
    finish(g, 25);
    CHECK(atXZ(g, 20, 0));
    g.run(60, [] { return false; });
    CHECK(g.said("Back on solid ground")); unharmed(g);
}
SCENARIO(stays_afloat_at_sea) { // No shore in sight.
    g.fill({6, 55, -90}, {120, 63, 90}, "water");
    g.command("goto 50 0");
    finish(g, 40);
    CHECK(atXZ(g, 50, 0));
    g.run(60, [] { return false; });
    unharmed(g);
}
SCENARIO(mines_across_river) { // Digs from the bank, not from the water.
    river(g, 4, 12);
    g.fill({14, 64, 0}, {14, 64, 2}, "coal_ore");
    g.give("stone_pickaxe");
    g.command("mine coal_ore 3");
    finish(g, 30);
    CHECK(g.count("coal") == 3); unharmed(g);
}
SCENARIO(leaves_island) { // Nothing to mine without a swim.
    g.fill({-60, 55, -60}, {60, 63, 60}, "water");
    g.fill({-2, 55, -2}, {2, 63, 2}, "dirt");
    g.fill({14, 55, -3}, {20, 63, 3}, "dirt"); g.fill({17, 64, 0}, {17, 67, 0}, "oak_log");
    g.command("mine oak_log 3");
    finish(g, 60);
    CHECK(g.count("oak_log") == 3); unharmed(g);
}
SCENARIO(falls_into_deep_water) {
    g.fill({3, 55, -10}, {30, 63, 10}, "water");
    g.command("goto 40 64 0");
    g.run(1, [] { return false; });
    g.place(8.5, 60, .5); g.body.grounded = false;
    finish(g, 60);
    CHECK(atXZ(g, 40, 0));
}

// ----- Building -----

// Builds the plan where the player stands and returns the cells that differ from it.
static int build(Game& g, Plan& plan, double seconds, const std::function<void()>& meanwhile = [] {}) {
    plan.command(g);
    const bool ended = g.run(seconds, [&] { meanwhile(); return idle(); });
    const int wrong = plan.wrong(g);
    if (!ended) throw std::runtime_error("still building after " + std::to_string(int(seconds)) + " s, " + std::to_string(wrong) + " cells wrong");
    return wrong;
}
SCENARIO(build_wall) {
    Plan plan(5, 3, 1); plan.fill({0, 0, 0}, {4, 2, 0}, "cobblestone");
    g.give("cobblestone", 20); g.give("dirt", 3);
    CHECK(build(g, plan, 60) == 0); unharmed(g);
    CHECK(g.run(2, [&] { return g.count("dirt") == 3; })); // The scaffold is taken along again.
}
SCENARIO(build_hut) { // Door, window and a flat roof.
    Plan plan = hut();
    g.give("cobblestone", 64); g.give("oak_planks", 40); g.give("glass", 2); g.give("dirt", 5);
    CHECK(build(g, plan, 240) == 0); unharmed(g);
}
SCENARIO(build_among_flowers) { // A look past a narrow flower digs up the wall behind it.
    Plan plan = hut();
    for (int x = -3; x <= 8; ++x) for (int z = -3; z <= 8; ++z) if (x || z) g.put({x, Ground, z}, (x + z) % 2 ? "poppy" : "short_grass");
    g.give("cobblestone", 64); g.give("oak_planks", 40); g.give("glass", 2); g.give("dirt", 5);
    CHECK(build(g, plan, 240) == 0); unharmed(g);
    CHECK(g.count("cobblestone") <= 64 - 44); // Nothing was dug up and placed again.
}
SCENARIO(build_spares_chests) {
    Plan plan = hut();
    g.put({2, Ground, 2}, "chest"); g.put({4, Ground, 1}, "furnace"); g.put({3, Ground, 3}, "oak_planks");
    g.give("cobblestone", 64); g.give("oak_planks", 40); g.give("glass", 2); g.give("dirt", 5);
    CHECK(build(g, plan, 240) == 2); unharmed(g);
    CHECK(g.at({2, Ground, 2}) == "chest" && g.at({4, Ground, 1}) == "furnace" && g.said("left alone: chest at 2 64 2"));
}
SCENARIO(build_into_hillside) { // Finished walls would hide the earth in the far corners.
    Plan plan = hut();
    for (int x = 2; x <= 12; ++x) for (int z = -6; z <= 12; ++z) for (int y = Ground; y < Ground + 5; ++y) g.put({x, y, z}, "dirt");
    g.give("cobblestone", 64); g.give("oak_planks", 40); g.give("glass", 2); g.give("stone_shovel");
    CHECK(build(g, plan, 400) == 0); unharmed(g);
}
SCENARIO(build_under_tree) { // Leaves in front of the door and in the way of the roof.
    Plan plan = hut();
    for (int x = -4; x <= 6; ++x) for (int z = -3; z <= 7; ++z) for (int y = Ground + 1; y < Ground + 7; ++y)
        if (y > Ground + 1 || x < 0) g.put({x, y, z}, "oak_leaves");
    g.put({0, Ground + 1, 0}, "air");
    g.give("cobblestone", 64); g.give("oak_planks", 40); g.give("glass", 2); g.give("dirt", 8);
    CHECK(build(g, plan, 400) == 0); unharmed(g);
}
SCENARIO(build_high_wall) {
    Plan plan(6, 8, 1); plan.fill({0, 0, 0}, {5, 7, 0}, "stone_bricks");
    g.give("stone_bricks", 60); g.give("cobblestone", 16); g.give("stone_pickaxe");
    CHECK(build(g, plan, 240) == 0); unharmed(g);
    CHECK(g.run(2, [&] { return g.count("cobblestone") == 16; }));
}
SCENARIO(build_solid_block) {
    Plan plan(5, 5, 5); plan.fill({0, 0, 0}, {4, 4, 4}, "cobblestone");
    g.give("cobblestone", 64); g.give("cobblestone", 64); g.give("dirt", 8);
    CHECK(build(g, plan, 300) == 0); unharmed(g);
}
SCENARIO(build_house) { // A floor, a doorway, windows, a ceiling and a second floor.
    Plan plan(9, 8, 7);
    plan.fill({0, 0, 0}, {8, 0, 6}, "oak_planks");
    for (int floor : {1, 5}) {
        plan.fill({0, floor, 0}, {8, floor + 2, 6}, "cobblestone"); plan.fill({1, floor, 1}, {7, floor + 2, 5}, "air");
        for (int z : {0, 6}) for (int x : {2, 6}) plan.at(x, floor + 1, z) = "glass";
    }
    plan.fill({0, 1, 3}, {0, 2, 3}, "air");
    plan.fill({0, 4, 0}, {8, 4, 6}, "oak_planks");
    for (int i = 0; i < 4; ++i) { g.give("cobblestone", 64); g.give("oak_planks", 64); }
    g.give("glass", 8); g.give("dirt", 16); g.give("stone_pickaxe"); g.give("iron_axe");
    CHECK(build(g, plan, 900) == 0); unharmed(g);
}
SCENARIO(build_with_slow_buttons) {
    Plan plan(5, 5, 1); plan.fill({0, 0, 0}, {4, 4, 0}, "cobblestone");
    g.give("cobblestone", 30); g.give("dirt", 6);
    g.inputLag = 3;
    CHECK(build(g, plan, 120) == 0); unharmed(g);
}
SCENARIO(build_under_attack) { // Two zombies while it stands on its scaffold.
    Plan plan(6, 5, 1); plan.fill({0, 0, 0}, {5, 4, 0}, "cobblestone");
    g.give("cobblestone", 40); g.give("dirt", 8); g.give("iron_sword");
    int waves = 0;
    CHECK(build(g, plan, 240, [&] {
        if (waves < 3 && g.feet().y > Ground && g.near(12, Zombie).empty()) {
            ++waves;
            g.spawn(Zombie, {g.body.at.x + 6, Ground, g.body.at.z + 3}, 20); g.spawn(Zombie, {g.body.at.x - 5, Ground, g.body.at.z + 5}, 20);
        }
    }) == 0);
    CHECK(waves >= 1 && g.health >= 8);
    int left = 0;
    for (int x = -12; x <= 12; ++x) for (int z = -12; z <= 12; ++z) for (int y = Ground; y < Ground + 8; ++y) left += g.at({x, y, z}) == "dirt";
    CHECK(left == 0); // It cleans up the scaffold it was pushed from.
}
SCENARIO(build_without_scaffold) { // Says what is missing and goes on once it is there.
    Plan plan(3, 3, 1); plan.fill({0, 0, 0}, {2, 2, 0}, "glass");
    g.give("glass", 9); g.inputLag = 1; // None to spare: a touch at the very edge puts one beside the wall.
    bool helped = false;
    CHECK(build(g, plan, 60, [&] { if (!helped && g.said("Build waiting for: 1 dirt")) { g.give("dirt"); helped = true; } }) == 0);
    CHECK(helped); unharmed(g);
}

// ----- Mining -----

SCENARIO(mine_coal_visible) {
    g.give("stone_pickaxe");
    g.fill({8, 64, 0}, {8, 64, 2}, "coal_ore");
    g.command("mine coal_ore 3");
    finish(g, 15);
    CHECK(g.count("coal") == 3); unharmed(g);
}
SCENARIO(mine_coal_buried) {
    g.give("stone_pickaxe"); g.give("cooked_beef", 4);
    g.fill({10, 58, 0}, {11, 58, 1}, "coal_ore");
    g.command("mine coal_ore 4");
    finish(g, 25); // One of the four is skipped from the first place, and taken from the next instead of leaving.
    CHECK(g.count("coal") == 4); unharmed(g);
}
SCENARIO(mine_iron_deep) {
    g.give("stone_pickaxe");
    g.fill({12, 44, 5}, {13, 45, 5}, "iron_ore");
    g.command("mine iron_ore 4");
    finish(g, 120);
    CHECK(g.count("raw_iron") == 4); unharmed(g);
}
SCENARIO(mine_diamond_wrong_tool) { // Stone cannot harvest diamond: do not destroy it.
    g.give("stone_pickaxe");
    g.fill({6, 64, 0}, {6, 64, 1}, "diamond_ore");
    g.command("mine diamond_ore 2");
    g.run(20, idle);
    CHECK(g.at({6, 64, 0}) == "diamond_ore" && g.at({6, 64, 1}) == "diamond_ore");
}
SCENARIO(mine_logs) {
    for (int z = 0; z < 3; ++z) {
        g.fill({8 - 2, 67, 5 * z - 2}, {8 + 2, 69, 5 * z + 2}, "oak_leaves");
        g.fill({8, 64, 5 * z}, {8, 68, 5 * z}, "oak_log");
    }
    g.command("mine oak_log 8");
    finish(g, 75);
    CHECK(g.count("oak_log") >= 8); unharmed(g);
}
SCENARIO(mine_dead_button) { // The launcher drops every press: say so instead of standing there for minutes.
    for (int z = -1; z <= 1; ++z) g.fill({8, 64, 5 * z}, {8, 68, 5 * z}, "oak_log");
    g.deadButtons = true;
    g.command("mine oak_log 8");
    finish(g, 60);
    bool told = false;
    for (const auto& m : Bot::get().messages()) told |= m.text.find("Pojav Controls") != std::string::npos;
    CHECK(told && g.mined == 0); unharmed(g);
}
SCENARIO(mine_button_comes_back) { // Presses are lost at first; the task goes on once they arrive.
    for (int z = -1; z <= 1; ++z) g.fill({8, 64, 5 * z}, {8, 68, 5 * z}, "oak_log");
    g.deadButtons = true;
    g.command("mine oak_log 3");
    g.run(12, [] { return false; });
    CHECK(!idle());
    g.deadButtons = false;
    finish(g, 60);
    CHECK(g.count("oak_log") >= 3); unharmed(g);
}
SCENARIO(mine_next_to_lava) {
    g.give("iron_pickaxe");
    g.put({6, 63, 0}, "iron_ore"); g.put({7, 63, 0}, "lava");
    g.put({-6, 63, 0}, "iron_ore");
    g.command("mine iron_ore 1");
    finish(g, 30);
    CHECK(g.count("raw_iron") == 1); unharmed(g);
}
SCENARIO(mine_stone_64) {
    g.give("iron_pickaxe");
    g.command("mine stone 32");
    finish(g, 100);
    CHECK(g.count("cobblestone") >= 32); unharmed(g);
}
SCENARIO(mine_nothing_there) { // Explores, then stops with a message.
    g.give("stone_pickaxe");
    g.command("mine emerald_ore 1");
    g.run(240, idle);
    unharmed(g);
}

// ----- Smelting -----

// Ingots, once the retained goal is met.
void smelted(Game& g, int count, double seconds) {
    if (!g.run(seconds, [&] { return g.count("iron_ingot") >= count && g.screen == Screen::None; }))
        throw std::runtime_error("only " + std::to_string(g.count("iron_ingot")) + " ingots after " + std::to_string(int(seconds)) + " s");
}
SCENARIO(smelt_full_coal) { // One coal is exactly enough for eight.
    g.give("raw_iron", 8); g.give("coal", 1, 1); g.give("furnace", 1, 2);
    g.command("supply iron_ingot 8");
    smelted(g, 8, 110); unharmed(g);
}
SCENARIO(smelts_in_several_furnaces) { // 24 of them take four minutes in one.
    g.give("raw_iron", 24); g.give("coal", 8); g.give("cobblestone", 40); g.give("crafting_table"); g.give("stone_pickaxe"); g.give("furnace");
    g.command("supply iron_ingot 24"); CHECK(g.run(95, [&] { return g.count("iron_ingot") >= 24; }));
    CHECK(g.said("Furnace 3 burns")); CHECK(g.count("raw_iron") == 0); unharmed(g);
}
SCENARIO(smelts_the_meat_along) {
    g.give("raw_iron", 16); g.give("coal", 8); g.give("beef", 4); g.give("cobblestone", 40); g.give("crafting_table"); g.give("stone_pickaxe"); g.give("furnace", 4);
    g.command("supply iron_ingot 16"); CHECK(g.run(110, [&] { return g.count("iron_ingot") >= 16 && g.count("cooked_beef") >= 4; })); unharmed(g);
}
SCENARIO(empties_the_furnaces_after_a_fight) {
    g.give("raw_iron", 16); g.give("coal", 8); g.give("furnace", 4); g.give("crafting_table"); g.give("stone_pickaxe"); g.give("iron_sword");
    g.command("supply iron_ingot 16"); CHECK(g.run(60, [&] { return g.said("Furnace 2 burns"); }));
    g.spawn(Zombie, {g.body.at.x + 7, 64, g.body.at.z + 5}, 20);
    CHECK(g.run(150, [&] { return g.count("iron_ingot") >= 16; })); CHECK(g.health > 8);
}
SCENARIO(makes_all_iron_things_in_one_go) {
    g.fill({14, 60, -6}, {17, 63, -4}, "iron_ore"); g.fill({14, 60, 4}, {17, 62, 5}, "coal_ore");
    for (int x = 0; x < 4; ++x) g.fill({-8 - x * 3, 64, 0}, {-8 - x * 3, 68, 0}, "oak_log");
    g.give("cooked_beef", 12); g.give("oak_log", 16); g.give("stone_pickaxe"); g.give("stone_sword"); g.give("crafting_table");
    g.command("netherprep"); CHECK(g.run(330, [&] { return g.armor[1].item == "iron_chestplate" && g.armor[0].item == "iron_helmet" && g.count("shield") > 0; }));
    int stops = 0; for (const auto& line : g.log) if (line.text.find("checkpoint: smelt") != std::string::npos) ++stops;
    CHECK(stops <= 2); unharmed(g); // The second one after digging room for the last furnace, in the same place.
}
SCENARIO(goes_on_mining_when_the_pickaxe_breaks) { // A plain command, no preparation.
    g.fill({20, 56, -3}, {60, 60, 3}, "stone"); for (int i = 0; i < 12; ++i) g.put({24 + i * 3, 58, i % 3 - 1}, "coal_ore");
    g.give("cooked_beef", 12); g.give("oak_log", 4); g.give("cobblestone", 12); g.give("wooden_pickaxe"); g.give("crafting_table");
    for (auto& slot : g.slots) if (slot.item == "wooden_pickaxe") slot.worn = 50;
    g.command("mine coal_ore 8"); CHECK(g.run(200, [&] { return g.count("coal") >= 8; })); CHECK(g.toolsBroken >= 1); unharmed(g);
}
SCENARIO(makes_a_shovel_for_much_gravel) { // Nine in ten blocks hold no flint. The bow is in the hand.
    g.give("bow"); g.give("arrow", 8); g.give("oak_planks", 4); g.give("cobblestone", 8); g.give("stick", 6); g.give("feather", 12); g.give("crafting_table"); g.give("stone_pickaxe"); g.give("cooked_beef", 6);
    g.fill({14, 60, -4}, {24, 63, 4}, "gravel");
    g.command("supply arrow 40"); CHECK(g.run(200, [&] { return g.count("arrow") >= 40; })); CHECK(g.count("stone_shovel") == 1); unharmed(g);
}
SCENARIO(furnaces_do_not_hide_each_other) { // One cell wide and two high: no room side by side.
    g.fill({-12, 60, -12}, {12, 70, 12}, "stone"); g.fill({-4, 64, 0}, {4, 65, 0}, "air"); g.place(.5, 64, .5);
    g.give("raw_iron", 16); g.give("coal", 8); g.give("furnace", 3); g.give("crafting_table"); g.give("stone_pickaxe");
    g.command("supply iron_ingot 16"); CHECK(g.run(150, [&] { return g.count("iron_ingot") >= 16; }));
    CHECK(!g.said("out of sight")); unharmed(g);
}
SCENARIO(goes_on_without_a_furnace_out_of_sight) { // Somebody builds a wall in front of it.
    g.give("raw_iron", 16); g.give("coal", 8); g.give("furnace", 3); g.give("crafting_table"); g.give("stone_pickaxe");
    g.command("supply iron_ingot 10"); CHECK(g.run(60, [&] { return g.said("Furnace 2 burns"); }));
    for (int x = -4; x <= 4; ++x) for (int z = -4; z <= 4; ++z) if (g.at({x, 64, z}).ends_with("furnace")) {
        for (const BlockPos d : {BlockPos{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}, {0, 1, 0}}) if (g.at({x + d.x, 64 + d.y, z + d.z}) == "air" && !(x + d.x == g.feet().x && z + d.z == g.feet().z)) g.put({x + d.x, 64 + d.y, z + d.z}, "bedrock");
        break;
    }
    CHECK(g.run(200, [&] { return Bot::get().mode() == Bot::Mode::Idle && g.count("iron_ingot") >= 5; }));
}
SCENARIO(makes_another_pickaxe_when_one_wears_out) { // 131 blocks with one of stone.
    g.fill({20, 56, -3}, {60, 60, 3}, "stone"); for (int i = 0; i < 12; ++i) g.put({24 + i * 3, 58, i % 3 - 1}, "iron_ore");
    g.give("cooked_beef", 12); g.give("oak_log", 8); g.give("cobblestone", 12); g.give("stone_pickaxe"); g.give("crafting_table");
    for (auto& slot : g.slots) if (slot.item == "stone_pickaxe") slot.worn = 125;
    g.command("supply raw_iron 8"); CHECK(g.run(240, [&] { return g.count("raw_iron") >= 8; })); CHECK(g.toolsBroken >= 1); unharmed(g);
}
SCENARIO(smelt_fire_goes_out) { // Take back what is left and light it again.
    g.coalTicks = 1300;
    g.give("raw_iron", 8); g.give("coal", 2, 1); g.give("furnace", 1, 2);
    g.command("supply iron_ingot 8");
    smelted(g, 8, 170); unharmed(g);
}
SCENARIO(smelt_busy_furnace) { // Somebody else's furnace is left alone.
    g.put({2, Ground, 1}, "furnace"); g.furnaces[{2, Ground, 1}].input = {"beef", 5};
    g.give("raw_iron", 3); g.give("coal", 1, 1); g.give("furnace", 1, 2);
    g.command("supply iron_ingot 3");
    smelted(g, 3, 90);
    CHECK(g.furnaces[{2, Ground, 1}].input.count == 5 && g.at({2, Ground, 1}) == "furnace"); unharmed(g);
}
SCENARIO(smelt_beside_fenced_zombie) { // Seen, but it never comes: no leaving the furnace for it again and again.
    g.give("iron_sword");
    g.fill({-12, 64, -4}, {-6, 64, 4}, "oak_fence"); g.fill({-11, 64, -3}, {-7, 64, 3}, "air");
    g.spawn(Zombie, {-8.5, 64, .5}, 20);
    g.give("raw_iron", 8); g.give("coal", 1); g.give("furnace");
    g.command("supply iron_ingot 8");
    smelted(g, 8, 150); unharmed(g);
}
SCENARIO(smelt_view_blocked) { // Something gets in the way before the furnace is opened.
    g.put({3, Ground, 0}, "furnace");
    g.give("raw_iron", 3); g.give("coal", 1, 1); g.give("stone_pickaxe", 1, 2);
    g.command("supply iron_ingot 3");
    CHECK(g.run(20, [&] { return g.said("checkpoint: smelt"); }));
    g.fill({2, Ground, -1}, {2, Ground + 1, 1}, "stone");
    smelted(g, 3, 90); unharmed(g);
}

// ----- Hunting -----

static void hunted(Game& g, const std::string& item, int count, double seconds) {
    if (!g.run(seconds, [&] { return g.count(item) >= count && idle(); }))
        throw std::runtime_error("only " + std::to_string(g.count(item)) + ' ' + item + " after " + std::to_string(int(seconds)) + " s");
}
SCENARIO(hunt_cows) { // They run when hit, and what falls lies some way off.
    g.give("stone_sword");
    for (int i = 0; i < 3; ++i) g.spawn(Cow, {14.5 + 3 * i, 64, 8.5}, 10);
    g.command("hunt raw_food 3");
    hunted(g, "beef", 3, 60); unharmed(g);
}
SCENARIO(hunt_out_of_sight) { // Nothing around: go and look.
    g.give("stone_sword");
    for (int i = 0; i < 3; ++i) g.spawn(Pig, {4.5 + 3 * i, 64, 70.5}, 10);
    g.command("hunt raw_food 2");
    hunted(g, "porkchop", 2, 120); unharmed(g);
}
SCENARIO(hunt_unreachable_first) { // The nearest one is walled in; the others are not.
    g.give("stone_sword");
    g.fill({5, 64, -2}, {9, 67, 2}, "bedrock"); g.fill({6, 64, -1}, {8, 66, 1}, "glass");
    g.put({7, 64, 0}, "air"); g.put({7, 65, 0}, "air");
    g.spawn(Cow, {7.5, 64, .5}, 10);
    for (int i = 0; i < 3; ++i) g.spawn(Cow, {24.5 + 3 * i, 64, 4.5}, 10);
    g.command("hunt raw_food 2");
    hunted(g, "beef", 2, 150); CHECK(g.at({7, 64, 0}) == "air" && g.near(12, Cow).size() + g.near(64, Cow).size() >= 1); unharmed(g);
}

// ----- Nether portals -----

SCENARIO(no_steak_for_a_small_hunger) { // After a fight without a scratch, or with a small one.
    g.give("iron_sword"); g.give("cooked_beef", 8); g.give("stone_pickaxe"); g.hunger = 17; g.saturation = 0;
    g.spawn(Zombie, {6.5, 64, .5}, 20); g.command("goto 40 64 0");
    CHECK(g.run(60, [&] { return atXZ(g, 40, 0); })); CHECK(g.near(64, Zombie).size() <= 1);
    g.health = 16; g.command("mine stone 6"); g.run(30, [] { return false; });
    CHECK(g.count("cooked_beef") == 8);
    g.health = 9; g.command("goto 0 64 0"); g.run(60, [&] { return g.count("cooked_beef") < 8; }); // This one is worth it.
}
static void netherKit(Game& g) {
    for (const char* item : {"diamond_pickaxe", "iron_sword", "flint_and_steel", "shield", "iron_helmet", "iron_chestplate",
                             "iron_leggings", "iron_boots", "golden_boots", "bucket", "crafting_table", "furnace"}) g.give(item);
    g.give("cobblestone", 128); g.give("cooked_beef", 28); g.give("oak_log", 24);
}
static void frame(Game& g, BlockPos p) { // Bottom left corner, along x.
    g.fill(p, {p.x + 3, p.y + 4, p.z}, "obsidian"); g.fill({p.x + 1, p.y + 1, p.z}, {p.x + 2, p.y + 3, p.z}, "air");
}
SCENARIO(portal_light_and_enter) {
    frame(g, {6, 63, 3});
    g.give("flint_and_steel");
    g.run(1, [] { return false; });
    g.command("lightnether");
    CHECK(g.run(30, [&] { return g.at({7, 64, 3}) == "portal"; }));
    finish(g, 5);
    g.command("enternether");
    CHECK(g.run(40, [&] { return g.dimension == 1; }));
    CHECK(g.run(20, [&] { return g.said("portal transition verified"); }));
    g.command("returnoverworld");
    CHECK(g.run(60, [&] { return g.dimension == 0; })); unharmed(g);
}
SCENARIO(portal_built_for_endprep) { // From ten obsidian to standing in the Nether.
    netherKit(g); g.give("obsidian", 10);
    g.command("endprep");
    CHECK(g.run(240, [&] { return g.dimension == 1; }));
    CHECK(g.run(20, [&] { return g.said("resuming preparation"); }));
    const auto arrived = g.feet();
    CHECK(g.run(60, [&] { return std::abs(g.feet().x - arrived.x) + std::abs(g.feet().z - arrived.z) > 12; })); // Off to look for blazes.
    unharmed(g);
}

// ----- Stronghold -----

void endKit(Game& g, int eyes = 20) {
    g.give("diamond_pickaxe"); g.give("iron_sword"); g.give("iron_shovel"); g.give("shield"); g.give("bow"); g.give("arrow", 64);
    g.armor = {{{"iron_helmet", 1}, {"iron_chestplate", 1}, {"iron_leggings", 1}, {"iron_boots", 1}}};
    if (eyes > 16) g.give("ender_eye", 16);
    if (eyes) g.give("ender_eye", eyes > 16 ? eyes - 16 : eyes);
    for (int i = 0; i < 3; ++i) g.give("cobblestone", 64);
    g.give("cooked_beef", 32); g.give("torch", 32); g.give("iron_pickaxe");
}
SCENARIO(stronghold_found_and_opened) { // Two eyes from afar, down through the rock, the spawner broken, all frames filled.
    buildStronghold(g, {260, 30, 150}, {225, 30, 140}, 5);
    endKit(g);
    g.command("stronghold");
    CHECK(g.run(700, [&] { return g.said("The End portal is open"); }));
    CHECK(g.at({260, 30, 150}) == "end_portal");
    CHECK(g.at({260, 30, 146}) != "mob_spawner");
    g.command("enterend");
    CHECK(g.run(60, [&] { return g.dimension == 2; }));
}
SCENARIO(stronghold_filled_without_a_pickaxe) { // Worn out on the way down. Stone will do to climb on, it can stay there.
    buildStronghold(g, {90, 40, 40}, {80, 40, 20});
    endKit(g); g.command("stronghold");
    CHECK(g.run(500, [&] { return g.said("filling the frames"); }));
    for (auto& slot : g.slots) if (slot.item.ends_with("_pickaxe") || slot.item == "dirt") slot = {};
    CHECK(g.run(200, [&] { return g.said("The End portal is open") || g.said("paused"); })); CHECK(g.said("The End portal is open"));
}
SCENARIO(gets_out_of_its_walls_in_the_portal_room) { // It had walled itself in there to recover, and no way led out.
    buildStronghold(g, {90, 40, 40}, {80, 40, 20});
    endKit(g); g.command("stronghold");
    const auto set = [&] { return std::count_if(g.log.begin(), g.log.end(), [](const auto& line) { return line.text.find("insertion verified") != std::string::npos; }); };
    CHECK(g.run(500, [&] { return set() >= 3 && g.feet().y == 38 && g.body.grounded; })); // On the floor.
    const auto at = g.feet();
    for (int y = 0; y < 2; ++y) for (const auto& d : {BlockPos{1, 0, 0}, BlockPos{-1, 0, 0}, BlockPos{0, 0, 1}, BlockPos{0, 0, -1}})
        if (g.at({at.x + d.x, at.y + y, at.z + d.z}) == "air") g.put({at.x + d.x, at.y + y, at.z + d.z}, "dirt");
    g.put({at.x, at.y + 2, at.z}, "dirt");
    CHECK(g.run(200, [&] { return g.said("The End portal is open") || g.said("paused"); })); CHECK(g.said("The End portal is open"));
}
SCENARIO(leaves_the_portal_room_for_coal) { // The portal open, the meat raw: the bricks kept it in there until it gave up.
    buildStronghold(g, {90, 40, 40}, {80, 40, 20});
    g.fill({104, 40, 38}, {105, 41, 42}, "coal_ore");
    endKit(g); g.command("beatgame");
    const auto set = [&] { return std::count_if(g.log.begin(), g.log.end(), [](const auto& line) { return line.text.find("insertion verified") != std::string::npos; }); };
    CHECK(g.run(500, [&] { return set() >= 3; }));
    for (auto& slot : g.slots) if (slot.item == "cooked_beef" || slot.item == "torch") slot = {};
    g.give("chicken", 20); g.give("furnace"); g.give("crafting_table");
    CHECK(g.run(200, [&] { return g.said("The End portal is open"); }));
    for (int x = 85; x <= 95; ++x) for (int y = 37; y <= 44; ++y) for (int z = 30; z <= 45; ++z) // Neither the door nor its own tunnel leads out.
        if ((x == 85 || x == 95 || y == 37 || y == 44 || z == 30 || z == 45) && g.at({x, y, z}) != "stone_bricks") g.put({x, y, z}, "stone_bricks");
    CHECK(g.run(300, [&] { return g.count("coal") > 0; }));
}
SCENARIO(counts_the_eyes_in_the_frames) { // Stopped with most of them filled: no need of twelve more.
    buildStronghold(g, {90, 40, 40}, {80, 40, 20});
    endKit(g, 14); g.command("stronghold");
    const auto set = [&] { return std::count_if(g.log.begin(), g.log.end(), [](const auto& line) { return line.text.find("insertion verified") != std::string::npos; }); };
    CHECK(g.run(500, [&] { return set() >= 5; }));
    g.command("stop"); g.run(3, [] { return false; }); CHECK(g.count("ender_eye") < 12);
    g.command("stronghold");
    CHECK(g.run(200, [&] { return g.said("The End portal is open") || g.said("The portal takes"); })); CHECK(g.said("The End portal is open"));
}
SCENARIO(goes_on_when_the_other_place_is_far) { // The way to try again elsewhere takes over a minute by hand: the task must not get lost over it.
    buildStronghold(g, {90, 40, 40}, {80, 40, 20});
    for (int x = 87; x <= 93; ++x) for (int z = 37; z <= 43; ++z) if (g.at({x, 40, z}).starts_with("end_portal_frame")) g.put({x, 41, z}, "bedrock");
    endKit(g); g.command("beatgame");
    CHECK(g.run(500, [&] { return g.said("End portal paused"); }));
    for (auto& slot : g.slots) if (slot.item.ends_with("_pickaxe")) slot = {};
    CHECK(g.run(200, [&] { return g.said("in another place"); }));
    const auto taken = [&] { return std::count_if(g.log.begin(), g.log.end(), [](const auto& line) { return line.text.find("Looking for the stronghold") != std::string::npos; }); };
    const auto before = taken();
    CHECK(g.run(150, [&] { return taken() > before; })); CHECK(!g.said("stop the active task first"));
}
SCENARIO(stronghold_keeps_twelve_eyes) { // Eyes that break must not leave the portal short.
    endKit(g, 11);
    g.command("stronghold"); g.run(3, [] { return false; });
    CHECK(g.said("12 eyes") && !g.eyesThrown);
    g.give("ender_eye", 1); g.stronghold = BlockPos{300, 30, 0};
    g.command("stronghold"); g.run(20, [] { return false; });
    CHECK(g.said("Stronghold paused: 12 eyes are for the portal") && !g.eyesThrown);
}
SCENARIO(beatgame_goes_on_to_the_stronghold) {
    buildStronghold(g, {90, 40, 40}, {80, 40, 20});
    endKit(g); g.give("diamond_sword"); g.give("cobblestone", 64);
    for (auto& piece : g.armor) g.give(std::exchange(piece, {}).item);
    g.command("beatgame");
    CHECK(g.run(60, [&] { return g.said("on to the stronghold"); }));
    CHECK(g.run(500, [&] { return g.said("The End portal is open"); }));
    g.endSeed = 32; // And through it, past the dragon and home by the credits.
    CHECK(g.run(60, [&] { return g.dimension == 2; }));
    CHECK(g.run(1500, [&] { return g.won; }));
    CHECK(g.run(30, [&] { return g.dimension == 0 && g.said("End exit: Overworld transition verified"); }));
}
SCENARIO(goes_back_down_to_the_open_portal) { // From right above the room, where only its bricks are in the way.
    buildStronghold(g, {90, 40, 40}, {80, 40, 20});
    endKit(g); g.give("diamond_sword"); g.give("cobblestone", 64);
    g.command("beatgame"); CHECK(g.run(60, [&] { return g.said("on to the stronghold"); }));
    for (auto& slot : g.slots) if (slot.item == "arrow") slot = {};
    CHECK(g.run(500, [&] { return g.said("Before the dragon you still need 24 arrows"); }));
    g.give("arrow", 64); g.place(90.5, 64, 40.5); g.endSeed = 32;
    CHECK(g.run(240, [&] { return g.dimension == 2; }));
}
static void intoEnd(Game& g, int seed) {
    g.endSeed = seed; g.dimension = 2; g.monsters = false; g.buildEnd(); g.place(100.5, 49, .5); endKit(g, 0);
}
SCENARIO(dragon_falls_and_the_bot_stays) { // The exit is only taken when asked for.
    intoEnd(g, 33);
    g.command("dragon");
    CHECK(g.run(1500, [&] { return g.dragon.phase == Dragon::Dead && g.said("The dragon is dead!"); }));
    g.run(20, [] { return false; });
    CHECK(g.dimension == 2 && !g.won);
    g.command("dragon exit");
    CHECK(g.run(120, [&] { return g.won; }));
}
SCENARIO(gets_into_the_exit_after_a_shove) { // It gave up one step before the credits.
    intoEnd(g, 33);
    g.command("dragon"); CHECK(g.run(1500, [&] { return g.dragon.phase == Dragon::Dead && g.said("The dragon is dead!"); })); g.run(20, [] { return false; });
    g.command("dragon exit"); CHECK(g.run(120, [&] { return g.said("going home") || g.won; }));
    if (!g.won) { // One foot on the corner of the rim, the rest over the portal.
        int y = 80; while (y > 50 && g.at({-1, y, -1}) != "end_portal") --y;
        g.place(-.77, y + 1, -.81); CHECK(g.run(60, [&] { return g.won; }));
    }
}
SCENARIO(finishes_the_dragon_without_food) { // Hurt, and nothing to heal with: waiting would never end.
    intoEnd(g, 33);
    for (auto& slot : g.slots) if (slot.item == "cooked_beef") slot = {};
    g.command("dragon"); CHECK(g.run(300, [&] { return g.dragon.phase != Dragon::Dead && g.said("crystal destroyed"); }));
    g.hunger = 12; g.saturation = 0; g.health = 11;
    CHECK(g.run(60, [&] { g.health = std::max(g.health, 8.); return g.said("finishing the fight as it is"); }));
}
SCENARIO(falls_into_the_end_unprepared) { // Through the open portal while still gathering: nothing to gather there, and no way back.
    intoEnd(g, 33);
    for (auto& slot : g.slots) if (slot.item == "arrow" || slot.item == "iron_pickaxe") slot = {};
    g.command("beatgame");
    CHECK(g.run(20, [&] { return g.said("Fighting the dragon"); })); CHECK(!g.said("Trying that again"));
}
SCENARIO(dragon_only_in_the_end) {
    endKit(g);
    g.command("dragon"); g.run(3, [] { return false; });
    CHECK(g.dimension == 0 && !g.arrowsShot);
}
SCENARIO(portal_with_a_full_hotbar) { // The frame wants cobblestone, the way up earth, and only one of them had a place.
    g.give("diamond_pickaxe"); g.give("iron_sword"); g.give("iron_shovel"); g.give("flint_and_steel"); g.give("shield"); g.give("bucket");
    g.give("iron_axe"); g.give("torch", 9); g.give("cooked_beef", 24);
    for (const char* piece : {"iron_helmet", "iron_chestplate", "iron_leggings", "iron_boots", "golden_boots"}) g.give(piece);
    g.give("dirt", 4); g.give("cobblestone", 64); g.give("cobblestone", 64); g.give("obsidian", 10); g.give("oak_log", 24);
    g.command("endprep");
    CHECK(g.run(300, [&] { return g.dimension == 1; }));
    unharmed(g);
}
SCENARIO(portal_dug_into_rock) { // In a mine there is no open place for it.
    g.fill({-20, 60, -20}, {20, 80, 20}, "stone"); g.fill({-6, 64, 0}, {6, 65, 0}, "air");
    g.put({2, 64, 1}, "chest"); g.put({-4, 66, 2}, "lava");
    netherKit(g); g.give("obsidian", 10);
    g.command("endprep");
    CHECK(g.run(300, [&] { return g.dimension == 1; }));
    unharmed(g);
}
SCENARIO(portal_finished_later) { // Two blocks short: it mines them and comes back.
    netherKit(g); g.give("obsidian", 8);
    g.put({16, 64, 5}, "obsidian"); g.put({16, 64, 7}, "obsidian");
    g.command("endprep");
    CHECK(g.run(300, [&] { return g.dimension == 1; }));
    unharmed(g);
}

SCENARIO(portal_moved_elsewhere) { // Where it cannot be finished it is given up, obsidian and all.
    netherKit(g); g.give("obsidian", 10);
    g.command("set allowPlace false"); g.command("endprep");
    CHECK(g.run(120, [&] { return g.said("frame cannot be finished here"); })); CHECK(!g.holdsInput());
    g.command("set allowPlace true"); g.place(30.5, 64, 30.5);
    g.command("resume");
    CHECK(g.run(300, [&] { return g.dimension == 1; }));
    unharmed(g);
}
SCENARIO(portal_waits_for_obsidian) { // No water in the whole world to make it with: it says so, and goes on once it is there.
    netherKit(g);
    g.command("endprep");
    CHECK(g.run(30, [&] { return g.said("No obsidian around here; making it"); }));
    CHECK(g.run(900, [&] { return g.said("Obsidian paused: no water found"); })); CHECK(!g.holdsInput());
    g.give("obsidian", 10);
    g.command("resume");
    CHECK(g.run(300, [&] { return g.dimension == 1; }));
    unharmed(g);
}

SCENARIO(portal_among_leaves) { // Nobody can stand in front of it, and the fire would not be seen either.
    frame(g, {6, 63, 3}); g.fill({3, 64, 4}, {12, 67, 7}, "oak_leaves"); g.fill({3, 64, -1}, {12, 67, 2}, "oak_leaves");
    g.give("flint_and_steel"); g.give("dirt", 32);
    g.command("lightnether");
    CHECK(g.run(90, [&] { return g.at({7, 64, 3}) == "portal"; }));
    finish(g, 5);
    g.command("enternether");
    CHECK(g.run(60, [&] { return g.dimension == 1; })); unharmed(g);
}

// ----- In the Nether -----

// Into a cavern with a floor at 64, a roof at 90 and whatever `there` puts in between, 0 for nothing.
static void intoNether(Game& g, const std::function<const char*(int, int, int)>& there) {
    g.elsewhere = [there](Game::Chunk& c, int cx, int cz) {
        static const auto rock = Game::id("netherrack"), bedrock = Game::id("bedrock");
        for (int x = 0; x < 16; ++x) for (int z = 0; z < 16; ++z) for (int y = 0; y < 100; ++y) {
            if (y < 64 || y > 90) Game::cell(c, x, y, z) = y == 0 || y == 99 ? bedrock : rock;
            if (y > 30 && y < 80) if (const char* name = there(cx * 16 + x, y, cz * 16 + z)) Game::cell(c, x, y, z) = Game::id(name);
        }
    };
    frame(g, {3, 63, 3}); g.fill({4, 64, 3}, {5, 66, 3}, "portal");
    netherKit(g); g.give("obsidian", 10);
    g.command("endprep");
    CHECK(g.run(60, [&] { return g.dimension == 1; }));
}
// Level with the ground, 24 blocks long, with a spawner in the middle.
static const char* fortress(int x, int y, int z, int from) {
    if (x < from || x > from + 24 || std::abs(z) > 8) return nullptr;
    return y >= 58 && y < 64 ? "nether_brick" : x == from + 12 && y == 64 && !z ? "mob_spawner" : nullptr;
}
SCENARIO(nether_finds_fortress) { // Out of sight at first. A bastion in the parts around it, as the game builds them, so the fortress is in the last one.
    intoNether(g, [](int x, int y, int z) -> const char* {
        for (const auto& [bx, bz] : {std::pair{100, 100}, {200, -300}, {-260, -280}})
            if (x >= bx && x <= bx + 40 && z >= bz && z <= bz + 40 && y >= 60 && y < 79) return "polished_blackstone_bricks";
        return fortress(x, y, z, -170);
    });
    CHECK(g.run(600, [&] { return g.said("fortress in sight"); }));
    CHECK(g.said("Hunt: a bastion at")); CHECK(g.run(60, [&] { return g.feet().x < -140; })); unharmed(g);
}
SCENARIO(nether_search_does_not_circle) { // Back across its own tracks, where that is the way to new ground.
    intoNether(g, [](int, int, int) -> const char* { return nullptr; });
    double most = 0, since = 0; std::size_t known = 0;
    g.run(900, [&] {
        const auto n = std::size_t(std::count_if(g.log.begin(), g.log.end(), [](const auto& line) { return line.text.find("fortress not seen in") != std::string::npos; }));
        if (n != known) { known = n; since = g.seconds(); }
        most = std::max(most, g.seconds() - since); return false;
    });
    CHECK(known > 12 && most < 100); unharmed(g);
}
SCENARIO(nether_far_fortress) { // Farther than twenty minutes of searching: on, as long as there is new ground.
    intoNether(g, [](int x, int y, int z) { return fortress(x, y, z, 1000); });
    CHECK(g.run(5400, [&] { return g.said("fortress in sight") || g.said("paused"); }));
    CHECK(g.said("fortress in sight") && g.seconds() > 1260); unharmed(g);
}
SCENARIO(nether_bridge) { // No way around a chasm above lava, and the same way back.
    intoNether(g, [](int x, int y, int z) -> const char* {
        if (x >= 20 && x < 32) return y < 34 ? "lava" : y < 64 ? "air" : nullptr;
        return fortress(x, y, z, 44);
    });
    CHECK(g.run(200, [&] { return g.feet().x >= 40; }));
    g.command("stop"); g.run(1, [] { return false; });
    g.command("returnoverworld");
    CHECK(g.run(200, [&] { return g.dimension == 0; })); unharmed(g);
}
// ----- Obsidian from lava and water -----

static void pool(Game& g, BlockPos from, BlockPos to, const char* liquid) {
    g.fill({from.x - 1, 61, from.z - 1}, {to.x + 1, 63, to.z + 1}, "stone");
    g.fill({from.x, 63, from.z}, {to.x, 63, to.z}, liquid);
}
static void castKit(Game& g) {
    g.give("diamond_pickaxe"); g.give("bucket"); g.give("iron_sword"); g.give("iron_shovel"); g.give("cobblestone", 32); g.give("cooked_beef", 16);
}
SCENARIO(cast_obsidian) {
    pool(g, {14, 0, -3}, {17, 0, 0}, "water"); pool(g, {2, 0, 14}, {8, 0, 19}, "lava");
    castKit(g);
    g.command("supply obsidian 10");
    CHECK(g.run(420, [&] { return g.count("obsidian") >= 10; })); unharmed(g);
    CHECK(g.count("bucket") == 1);
}
SCENARIO(cast_obsidian_by_mine) { // Nothing ready-made anywhere: the same, without being told how.
    pool(g, {14, 0, -3}, {17, 0, 0}, "water"); pool(g, {2, 0, 14}, {8, 0, 19}, "lava");
    castKit(g); g.give("obsidian", 2);
    g.command("mine obsidian 2");
    CHECK(g.run(300, [&] { return g.count("obsidian") >= 4; })); unharmed(g);
}
SCENARIO(cast_obsidian_makes_the_bucket) {
    pool(g, {14, 0, -3}, {17, 0, 0}, "water"); pool(g, {2, 0, 14}, {8, 0, 19}, "lava");
    g.give("diamond_pickaxe"); g.give("iron_ingot", 3); g.give("crafting_table"); g.give("iron_shovel");
    g.command("supply obsidian 1");
    CHECK(g.run(200, [&] { return g.count("obsidian") >= 1; })); unharmed(g);
}
SCENARIO(cast_obsidian_past_a_rivulet) { // Lava that ran over the ground is called lava, too, but only its spring fills a bucket.
    pool(g, {14, 0, -3}, {17, 0, 0}, "water"); pool(g, {-9, 0, -23}, {-3, 0, -18}, "lava");
    for (const BlockPos c : {BlockPos{7, 63, 17}, {22, 63, 19}}) { pool(g, {c.x - 3, 0, c.z - 3}, {c.x + 3, 0, c.z + 3}, "air"); g.put(c, "lava"); g.update(c, 1); }
    g.run(10, [] { return false; }); CHECK(g.at({8, 63, 18}) == "lava");
    castKit(g); g.command("supply obsidian 3");
    CHECK(g.run(240, [&] { return g.count("obsidian") >= 3; })); unharmed(g);
}
SCENARIO(cast_obsidian_in_a_slow_game) { // The bucket is full only some ticks after the touch.
    pool(g, {14, 0, -3}, {17, 0, 0}, "water"); pool(g, {2, 0, 14}, {8, 0, 19}, "lava");
    castKit(g); g.inputLag = 6; g.command("supply obsidian 3");
    CHECK(g.run(180, [&] { return g.count("obsidian") >= 3; })); unharmed(g);
}
SCENARIO(cast_obsidian_with_a_dead_bucket) { // It never fills: said plainly instead of going to and fro for ever.
    pool(g, {14, 0, -3}, {17, 0, 0}, "water"); pool(g, {2, 0, 14}, {8, 0, 19}, "lava");
    castKit(g); g.run(.2, [] { return false; }); g.command("supply obsidian 1");
    CHECK(g.run(60, [&] { return g.count("water_bucket") > 0; })); g.deadBucket = true;
    CHECK(g.run(120, [&] { return g.said("the game does not fill the bucket here"); })); CHECK(g.travelled < 120); unharmed(g);
}
SCENARIO(cast_obsidian_in_a_cave) { // Lava lies under the ground, out of sight; water is up here.
    pool(g, {14, 0, -3}, {17, 0, 0}, "water");
    g.fill({-60, 20, -60}, {60, 61, 60}, "stone");
    g.fill({-30, 24, -30}, {30, 30, 30}, "air"); g.fill({-24, 23, -24}, {-14, 23, 24}, "lava"); g.fill({14, 23, -24}, {24, 23, 24}, "lava");
    castKit(g); g.give("torch", 32);
    g.command("supply obsidian 3");
    CHECK(g.run(900, [&] { return g.count("obsidian") >= 3; }));
}
SCENARIO(cast_obsidian_survives_a_stop) { // The water stands there already: on from there.
    pool(g, {14, 0, -3}, {17, 0, 0}, "water"); pool(g, {2, 0, 14}, {8, 0, 19}, "lava");
    castKit(g);
    g.command("supply obsidian 4");
    CHECK(g.run(300, [&] { return g.count("obsidian") >= 1; }));
    g.command("stop"); g.run(3, [] { return false; });
    g.command("supply obsidian 4");
    CHECK(g.run(300, [&] { return g.count("obsidian") >= 4; })); unharmed(g);
}
SCENARIO(endprep_without_obsidian) { // From the kit to the other side, with obsidian it has made itself.
    pool(g, {14, 0, -3}, {17, 0, 0}, "water"); pool(g, {2, 0, 14}, {8, 0, 19}, "lava");
    castKit(g); g.give("shield"); g.give("flint_and_steel"); g.give("golden_boots");
    for (const char* piece : {"iron_helmet", "iron_chestplate", "iron_leggings", "iron_boots"}) g.give(piece);
    g.give("cobblestone", 64); g.give("cooked_beef", 16); g.give("oak_log", 24); g.give("torch", 16);
    g.command("endprep");
    CHECK(g.run(900, [&] { return g.dimension == 1; }));
}

SCENARIO(nether_from_a_rim) { // The middle of the player is past the edge already: no bridge can begin there.
    intoNether(g, [](int x, int y, int) -> const char* { return x < 20 || x > 25 || y > 63 ? nullptr : y < 34 ? "lava" : "air"; });
    g.command("stop"); g.run(1, [] { return false; });
    g.body.at = {20.25, 64, .5};
    g.command("goto 30 64 0");
    finish(g, 60);
    CHECK(atXZ(g, 30, 0)); unharmed(g);
}
SCENARIO(nether_recovers_behind_walls) { // Hurt in a fight: not on to the next one before it has healed.
    intoNether(g, [](int, int, int) { return nullptr; });
    g.give("blaze_rod", 10); // Off for the pearls.
    g.run(6, [] { return false; });
    g.run(20, [&] { return g.feet().z > 8 || g.feet().x > 8; });
    g.health = 9; g.spawn(Zombie, {g.body.at.x + 1, 64, g.body.at.z + 6}, 20);
    CHECK(g.run(60, [&] { return g.said("Walling in to recover"); }));
    CHECK(g.run(150, [&] { return g.said("Recovered; going on"); })); CHECK(g.health >= 17);
    const auto from = g.feet();
    CHECK(g.run(40, [&] { return std::abs(g.feet().x - from.x) + std::abs(g.feet().z - from.z) > 12; }));
}
static void fetchesRods(Game& g, int rods, double seconds) {
    intoNether(g, [](int x, int y, int z) { return fortress(x, y, z, 40); });
    g.spawners.push_back({{52, 64, 0}}); g.monsters = true;
    CHECK(g.run(seconds, [&] { return g.count("blaze_rod") + g.count("blaze_powder") / 2 >= rods; }));
}
SCENARIO(nether_eight_rods) { fetchesRods(g, 8, 1500); }
SCENARIO(nether_health_unknown) { g.healthKnown = false; fetchesRods(g, 1, 600); }
SCENARIO(nether_pickaxe_breaks_in_the_shelter) { // It sat there for ever, hewing at the wall with the sword.
    intoNether(g, [](int x, int y, int z) { return fortress(x, y, z, 40); });
    g.spawners.push_back({{52, 64, 0}}); g.monsters = true;
    CHECK(g.run(100, [&] { return g.said("shelter ready"); }));
    for (auto& slot : g.slots) if (slot.item.ends_with("_pickaxe")) slot = {};
    for (std::size_t i = 9, left = 2; i < g.slots.size() && left; ++i) if (g.slots[i].item.empty()) { g.slots[i] = {"diamond_pickaxe", 1}; --left; }
    CHECK(g.run(60, [&] { return g.said("another pickaxe for the shelter"); }));
    CHECK(g.run(600, [&] { return g.count("blaze_rod") + g.count("blaze_powder") / 2 >= 3; }));
}
SCENARIO(nether_starving) { // Hurt, too hungry to heal and nothing to eat: home for food instead of waiting for ever.
    intoNether(g, [](int x, int y, int z) { return fortress(x, y, z, 40); });
    g.spawners.push_back({{52, 64, 0}}); g.monsters = true;
    CHECK(g.run(100, [&] { return g.said("shelter ready"); }));
    for (auto& slot : g.slots) if (slot.item == "cooked_beef") slot = {};
    g.hunger = 12; g.health = 8;
    CHECK(g.run(120, [&] { return g.said("nothing left to eat"); }));
    CHECK(g.run(200, [&] { return g.dimension == 0; }));
}
SCENARIO(leaves_fire) {
    g.give("stone_pickaxe");
    g.fill({12, 64, 0}, {12, 64, 3}, "coal_ore");
    g.command("mine coal_ore 4");
    g.run(3, [&] { return g.feet().x >= 10; });
    const auto here = g.feet(); g.fill({here.x - 1, 64, here.z - 1}, {here.x + 1, 64, here.z + 1}, "fire");
    CHECK(g.run(2, [&] { return g.at(g.feet()) != "fire"; }));
    finish(g, 40);
    CHECK(g.count("coal") == 4); CHECK(g.health >= 14);
}

// ----- Inventory -----

SCENARIO(drops_junk_for_room) { // Picked up along the way; what was there before stays.
    g.give("stone_pickaxe", 1, 0); g.give("bone", 2, 1);
    for (int slot = 2; slot < 36; ++slot) if (slot != 4 && slot != 5) g.give("paper", 64, slot);
    g.fill({12, 64, 0}, {12, 64, 2}, "coal_ore");
    g.command("mine coal_ore 3");
    g.run(.5, [] { return false; });
    g.give("leather", 3, 4); g.give("white_wool", 2, 5);
    finish(g, 60);
    CHECK(g.count("coal") == 3 && g.count("bone") == 2 && g.count("leather") + g.count("white_wool") < 5); unharmed(g);
}

static void stuff(Game& g, const std::vector<const char*>& items, int from) { for (const char* item : items) g.give(item, 5, from++); }
// Three free slots, and seven that hold nothing of use.
static void junkBag(Game& g) {
    g.give("iron_pickaxe", 1, 0); g.give("iron_sword", 1, 1); g.give("cooked_beef", 9, 2); g.give("cobblestone", 40, 3); g.give("diamond", 5, 4);
    for (int slot = 9; slot < 31; ++slot) g.give("paper", 64, slot);
    int slot = 5; for (const char* item : {"andesite", "tuff", "granite", "diorite"}) g.give(item, 30, slot++);
    slot = 31; for (const char* item : {"calcite", "basalt"}) g.give(item, 12, slot++);
}
static int junkLeft(Game& g) { int n = 0; for (const char* item : {"andesite", "tuff", "granite", "diorite", "calcite", "basalt"}) n += g.count(item); return n; }
SCENARIO(makes_room_while_something_is_made) { // Every slot taken in the middle of a recipe.
    g.give("iron_pickaxe", 1, 0); g.give("iron_sword", 1, 1); g.give("cooked_beef", 9, 2); g.give("diamond", 5, 3);
    g.give("flint", 4, 4); g.give("stick", 4, 5); g.give("feather", 4, 6); g.give("crafting_table", 1, 7);
    g.command("supply arrow 8"); CHECK(g.run(30, [&] { return g.count("crafting_table") == 0; }));
    for (int slot = 0; slot < 36; ++slot) if (!g.slots[slot].count) g.slots[slot] = {slot >= 8 && slot < 25 ? "paper" : "cobblestone", 64};
    CHECK(g.run(60, [&] { return g.count("arrow") >= 8; })); CHECK(g.returned <= 4); unharmed(g);
}
SCENARIO(makes_room_for_a_tool_in_the_bag) { // The axe lies in the bag and would need a slot itself.
    for (const char* item : {"iron_sword", "bow", "shield", "bucket", "flint_and_steel", "diamond", "cooked_beef", "iron_pickaxe"}) g.give(item);
    g.fill({20, 64, 0}, {20, 68, 0}, "oak_log"); g.command("supply oak_log 1"); g.step();
    g.slots[8] = {"cobblestone", 64};
    for (int slot = 9; slot < 36; ++slot) g.slots[slot] = {slot < 26 ? "paper" : "cobblestone", 64};
    g.slots[20] = {"iron_shovel", 1}; g.slots[21] = {"iron_axe", 1};
    CHECK(g.run(150, [&] { return g.count("oak_log") >= 1; })); CHECK(g.returned <= 4); unharmed(g);
}
// On the way down through solid stone the bag fills up in the middle of the stairs.
static void fullOnTheStairs(Game& g) {
    g.fill({-10, 20, -20}, {60, 110, 20}, "stone"); g.fill({-1, 64, 0}, {2, 65, 0}, "air"); g.fill({14, 34, 0}, {15, 35, 1}, "diamond_ore");
    g.give("iron_pickaxe", 1, 0); g.give("iron_sword", 1, 1); g.give("cooked_beef", 9, 2); g.give("cobblestone", 30, 3);
    g.command("mine diamond 4"); CHECK(g.run(60, [&] { return g.feet().y <= 54; }));
    const char* junk[] = {"andesite", "tuff", "granite", "diorite", "cobbled_deepslate", "dirt", "netherrack", "calcite"};
    for (int slot = 4; slot < 36; ++slot) if (!g.slots[slot].count) g.slots[slot] = {slot >= 9 && slot < 22 ? "paper" : junk[slot % 8], 24 + slot};
}
SCENARIO(keeps_everything_on_the_way) { // Lava, water and open ground beside the way: it neither stops nor throws.
    junkBag(g); pool(g, {10, 0, 4}, {13, 0, 7}, "lava"); pool(g, {24, 0, 4}, {28, 0, 8}, "water");
    g.command("goto 60 64 0"); finish(g, 25); CHECK(atXZ(g, 60, 0)); CHECK(g.thrown == 0); unharmed(g);
}
SCENARIO(keeps_everything_while_mining) { // Every slot is taken on the way down, but the diamonds have their place.
    fullOnTheStairs(g); g.slots[8] = {"diamond", 5}; const double from = g.seconds(); finish(g, 60);
    CHECK(g.count("diamond") >= 9 && g.thrown == 0 && g.seconds() - from < 35); unharmed(g);
}
SCENARIO(empties_the_bag_for_the_ore) { // Not one slot for the diamonds: nothing on the way down; then up once, everything out there, and back.
    fullOnTheStairs(g); g.run(170, [&] { return g.count("diamond") >= 4; }); // One trip, that is.
    CHECK(g.count("diamond") >= 4 && g.thrown > 200 && g.returned <= 4 && g.lowestThrow > 62); unharmed(g);
}
static void fullInAPocket(Game& g) { // Deep in the rock, and what is made needs a slot.
    g.fill({-20, 40, -20}, {20, 90, 20}, "stone"); g.fill({-1, 64, -1}, {1, 65, 1}, "air");
    const char* junk[] = {"andesite", "tuff", "granite", "diorite", "cobbled_deepslate", "dirt", "netherrack", "calcite"};
    g.give("iron_pickaxe", 1, 0); g.give("iron_sword", 1, 1); g.give("cooked_beef", 9, 2); g.give("oak_planks", 40, 3);
    for (int slot = 4; slot < 36; ++slot) g.give(slot >= 9 && slot < 22 ? "paper" : junk[slot % 8], 24 + slot, slot);
    g.command("supply stick 4"); g.run(200, [&] { return g.count("stick") >= 4 && junkLeft(g) == 0; });
}
SCENARIO(gets_at_the_junk_below) { // Nothing on the hotbar is junk: up there a stack of blocks goes first, then the rest.
    g.fill({-20, 40, -20}, {20, 90, 20}, "stone"); g.fill({-1, 64, -1}, {1, 65, 1}, "air");
    const char* junk[] = {"andesite", "tuff", "granite", "diorite"};
    g.give("iron_pickaxe", 1, 0); g.give("iron_sword", 1, 1); g.give("cooked_beef", 9, 2); g.give("oak_planks", 40, 3);
    for (int slot = 4; slot < 36; ++slot) if (slot < 9) g.give("cobblestone", 64, slot); else g.give(slot < 24 ? "paper" : junk[slot % 4], 30, slot);
    g.command("supply stick 4"); CHECK(g.run(200, [&] { return g.count("stick") >= 4 && junkLeft(g) == 0; }));
    CHECK(g.count("cobblestone") >= 128 && g.returned <= 4); unharmed(g);
}
SCENARIO(climbs_out_to_empty_the_bag) { // Up, everything out there, and on with the task.
    fullInAPocket(g); CHECK(g.count("stick") >= 4 && g.said("up to the surface to empty it") && g.said("throws the whole stack"));
    CHECK(g.thrown > 200 && g.returned <= 4 && g.lowestThrow > 63.5); unharmed(g);
}
SCENARIO(throws_one_at_a_time_when_it_must) { // Ctrl+Q throws one thing only, as Q does.
    g.stackDrop = 1; junkBag(g); for (int i = 0; i < 3; ++i) g.spawn(Cow, {24.5 + 3 * i, 64, 8.5}, 10);
    g.command("hunt raw_food 3"); CHECK(g.run(300, [&] { return g.count("beef") >= 3 && junkLeft(g) == 0; })); CHECK(g.said("one at a time") && g.returned <= 1); unharmed(g);
}
SCENARIO(throws_without_the_control_key) { // Or nothing at all.
    g.stackDrop = 0; junkBag(g); for (int i = 0; i < 3; ++i) g.spawn(Cow, {24.5 + 3 * i, 64, 8.5}, 10);
    g.command("hunt raw_food 3"); CHECK(g.run(300, [&] { return g.count("beef") >= 3 && junkLeft(g) == 0; })); CHECK(g.said("one at a time") && g.returned <= 1); unharmed(g);
}
SCENARIO(empties_the_bag_while_hunting) { // On the surface, all of it at once, and nothing of value.
    junkBag(g); g.give("rotten_flesh", 7, 33); for (int i = 0; i < 3; ++i) g.spawn(Cow, {24.5 + 3 * i, 64, 8.5}, 10);
    g.command("hunt raw_food 3"); CHECK(g.run(150, [&] { return g.count("beef") >= 3 && junkLeft(g) == 0; }));
    CHECK(g.count("diamond") == 5 && g.count("cobblestone") == 40 && g.count("paper") == 22 * 64 && g.count("rotten_flesh") == 0 && g.returned <= 1); unharmed(g);
}
SCENARIO(empties_the_bag_into_the_lava_of_the_nether) {
    intoNether(g, [](int x, int y, int z) { return x >= 10 && x <= 15 && z >= 4 && z <= 9 && y == 63 ? "lava" : (const char*)nullptr; });
    junkBag(g); g.command("goto 60 64 0"); finish(g, 120); CHECK(atXZ(g, 60, 0));
    CHECK(g.said("into the lava") && junkLeft(g) == 0 && g.returned == 0 && g.count("cobblestone") == 40); unharmed(g);
}
SCENARIO(keeps_everything_in_the_nether_without_lava) {
    intoNether(g, [](int, int, int) { return (const char*)nullptr; });
    junkBag(g); g.command("goto 60 64 0"); finish(g, 30); CHECK(atXZ(g, 60, 0)); CHECK(g.thrown == 0); unharmed(g);
}
SCENARIO(leaves_lava_it_cannot_reach) { // It throws half as far: a few pieces, then no more of that.
    intoNether(g, [](int x, int y, int z) { return x >= 10 && x <= 15 && z >= 4 && z <= 9 && y == 63 ? "lava" : (const char*)nullptr; });
    g.throwSpeed = .1; junkBag(g); g.command("goto 60 64 0"); finish(g, 60); CHECK(atXZ(g, 60, 0)); CHECK(g.thrown <= 8); unharmed(g);
}
SCENARIO(empties_the_bag_where_obsidian_is_made) {
    pool(g, {14, 0, -3}, {17, 0, 0}, "water"); pool(g, {2, 0, 14}, {8, 0, 19}, "lava"); castKit(g);
    for (const char* item : {"andesite", "tuff", "granite", "diorite", "calcite", "basalt"}) g.give(item, 30);
    g.command("supply obsidian 3"); CHECK(g.run(300, [&] { return g.count("obsidian") >= 3; }));
    CHECK(g.said("into the lava") && junkLeft(g) == 0 && g.returned <= 1); unharmed(g);
}
SCENARIO(never_throws_for_ever_in_a_tunnel) { // It may not go up: a few throws at the ore, then it says what is wrong.
    g.command("set carryOn false"); fullOnTheStairs(g); g.run(120, [] { return false; });
    CHECK(g.said("comes back here") && g.thrown <= 320 && g.highestThrow <= 40); unharmed(g);
}
SCENARIO(goes_on_when_nothing_can_be_thrown) { // A narrow passage somebody built, and no pickaxe: whatever is thrown lands at the feet.
    g.throwSpeed = .15; g.fill({-10, 60, -5}, {60, 70, 5}, "oak_planks"); g.fill({-1, 64, 0}, {45, 65, 0}, "air"); g.fill({44, 64, 0}, {44, 65, 0}, "oak_log");
    for (int slot = 0; slot < 35; ++slot) g.give(slot % 3 ? "paper" : "cobblestone", 64, slot);
    g.command("mine oak_log 2"); finish(g, 60); CHECK(g.count("oak_log") >= 2); unharmed(g);
}
SCENARIO(full_bag_beside_lava) { // Not one slot free: the ore has to wait for it.
    junkBag(g); for (int slot = 33; slot < 36; ++slot) g.give("paper", 64, slot);
    g.fill({6, 63, 4}, {9, 63, 7}, "lava"); g.fill({5, 62, 3}, {10, 62, 8}, "stone"); g.fill({12, 64, 0}, {12, 64, 2}, "coal_ore");
    g.command("mine coal_ore 3"); finish(g, 150); CHECK(g.count("coal") == 3 && g.said("into the lava") && g.returned <= 1); unharmed(g);
}
SCENARIO(full_bag_needs_no_help) { // Every slot taken, the junk below: one stack of the hotbar goes, then the junk.
    g.give("iron_pickaxe", 1, 0); g.give("iron_sword", 1, 1); g.give("cooked_beef", 9, 2); g.give("torch", 9, 3); g.give("cobblestone", 20, 4);
    g.give("diamond", 5, 5); g.give("bucket", 1, 6); g.give("shield", 1, 7); g.give("oak_log", 9, 8);
    for (int slot = 9; slot < 28; ++slot) g.give("paper", 64, slot);
    stuff(g, {"rotten_flesh", "bone", "white_wool", "granite", "leather", "tuff", "poppy", "wheat_seeds"}, 28);
    g.fill({12, 64, 0}, {12, 64, 2}, "coal_ore");
    g.command("mine coal_ore 3");
    finish(g, 90);
    CHECK(g.count("coal") == 3 && g.count("diamond") == 5 && g.count("bucket") == 1 && g.count("paper") == 19 * 64); unharmed(g);
}
SCENARIO(keeps_what_the_task_needs) { // Junk otherwise.
    g.give("stone_pickaxe", 1, 0); g.give("crafting_table", 1, 1); g.give("oak_planks", 3, 2);
    for (int slot = 3; slot < 33; ++slot) g.give("paper", 64, slot);
    g.command("supply white_bed 1");
    g.run(1, [] { return false; });
    g.give("white_wool", 3, 33); g.give("rotten_flesh", 4, 34);
    g.run(40, [&] { return g.count("rotten_flesh") == 0; });
    CHECK(g.count("white_wool") == 3 || g.count("white_bed") == 1);
}
SCENARIO(drop_found_later) { // Given up for lost, and then collected in passing: no need for another.
    g.give("stone_pickaxe");
    g.fill({12, 64, 0}, {12, 64, 2}, "coal_ore");
    g.command("mine coal_ore 3");
    CHECK(g.run(30, [&] { for (auto& e : g.entities) if (e->type == ItemType) { e->health = 0; return true; } return false; }));
    CHECK(g.run(60, [&] { return g.said("lost; mining more") && g.count("coal") == 2; }));
    g.run(3, [] { return false; });
    CHECK(!idle());
    g.give("coal", 1, 5);
    finish(g, 2);
}

// ----- Other tasks -----

SCENARIO(farm_wheat) {
    g.fill({3, 63, -2}, {7, 63, 2}, "farmland");
    g.fill({3, 64, -2}, {7, 64, 2}, "wheat");
    g.give("wheat_seeds", 8);
    g.command("farm");
    g.run(150, idle);
    CHECK(g.count("wheat") >= 20);
    int planted = 0;
    for (int x = 3; x <= 7; ++x) for (int z = -2; z <= 2; ++z) planted += g.at({x, 64, z}) == "wheat";
    CHECK(planted >= 20); unharmed(g);
}
SCENARIO(farm_around_water) { // The usual 9x9 field, and no seeds at the start.
    g.fill({3, 63, -4}, {11, 63, 4}, "farmland");
    g.fill({3, 64, -4}, {11, 64, 4}, "carrots");
    g.put({7, 63, 0}, "water"); g.put({7, 64, 0}, "air");
    g.command("farm");
    finish(g, 130);
    int planted = 0;
    for (int x = 3; x <= 11; ++x) for (int z = -4; z <= 4; ++z) planted += g.at({x, 64, z}) == "carrots";
    CHECK(planted >= 76); CHECK(g.count("carrot") >= 60 && !g.trampled); unharmed(g);
}
SCENARIO(farm_without_seeds) { // Harvests all the same when it cannot replant.
    g.fill({3, 63, 0}, {6, 63, 1}, "farmland");
    g.fill({3, 64, 0}, {6, 64, 1}, "wheat");
    g.fill({9, 63, 0}, {12, 63, 0}, "soul_sand");
    g.fill({9, 64, 0}, {12, 64, 0}, "nether_wart");
    g.command("farm");
    finish(g, 40);
    CHECK(g.mined == 12 && g.count("wheat") >= 7); unharmed(g);
}
SCENARIO(goto_village_path) { // Paths and fields are a little lower than a full block.
    for (int x = 2; x <= 18; ++x) g.put({x, 63, 0}, "grass_path");
    g.fill({6, 63, 1}, {12, 63, 5}, "farmland");
    g.fill({6, 64, 1}, {12, 64, 5}, "wheat");
    g.command("goto 20 0");
    finish(g, 7);
    CHECK(atXZ(g, 20, 0) && !g.jumps); unharmed(g);
}
SCENARIO(follow_player) {
    auto& friend_ = g.spawn(PlayerType, {6.5, 64, .5}, 20);
    friend_.label = "Friend";
    g.command("follow Friend");
    g.run(2, [] { return false; });
    for (int i = 0; i < 400; ++i) { friend_.body.at.x += .1; g.step(); }
    g.run(6, [] { return false; });
    CHECK(std::hypot(g.body.at.x - friend_.body.at.x, g.body.at.z - friend_.body.at.z) < 6);
    unharmed(g);
}
SCENARIO(eats_when_hungry) {
    g.give("stone_pickaxe"); g.give("cooked_beef", 5);
    g.hunger = 8;
    g.fill({20, 64, 0}, {20, 64, 4}, "coal_ore");
    g.command("mine coal_ore 5");
    finish(g, 40);
    CHECK(g.count("cooked_beef") < 5 && g.hunger > 8 && g.count("coal") == 5);
}
// Mines a few ores next to trouble; the ores must be there and the player well.
static void mineBeside(Game& g, double health) {
    g.fill({12, 64, 0}, {12, 64, 3}, "coal_ore");
    g.give("stone_pickaxe");
    g.command("mine coal_ore 4");
    finish(g, 60);
    CHECK(g.count("coal") == 4); CHECK(g.health >= health);
}
SCENARIO(fights_zombie) {
    g.give("iron_sword");
    g.spawn(Zombie, {9.5, 64, .5}, 20);
    mineBeside(g, 17); CHECK(g.near(64, Zombie).empty());
}
SCENARIO(fights_two_zombies) {
    g.give("iron_sword");
    g.spawn(Zombie, {9.5, 64, 3.5}, 20); g.spawn(Zombie, {9.5, 64, -3.5}, 20);
    mineBeside(g, 11); CHECK(g.near(64, Zombie).empty());
}
SCENARIO(fights_zombie_without_sword) {
    g.spawn(Zombie, {9.5, 64, .5}, 20);
    mineBeside(g, 14);
}
SCENARIO(fights_zombie_in_tunnel) { // No room to step aside.
    g.fill({-3, 64, -3}, {14, 67, 6}, "stone");
    g.fill({0, 64, 0}, {11, 65, 0}, "air");
    g.give("iron_sword");
    g.spawn(Zombie, {9.5, 64, .5}, 20);
    mineBeside(g, 11);
}
static void walkTo(Game& g, int x, int z, double limit) {
    g.command("goto " + std::to_string(x) + " " + std::to_string(z));
    CHECK(g.run(limit, [&] { return Bot::get().mode() == Bot::Mode::Idle; }));
    CHECK(std::abs(g.feet().x - x) <= 1 && std::abs(g.feet().z - z) <= 1);
}
SCENARIO(walks_around_creeper) { // Nothing to win from a fight with it on the way somewhere.
    g.give("stone_sword");
    g.spawn(Creeper, {16.5, 64, 1.5}, 20);
    walkTo(g, 45, 0, 30); unharmed(g);
}
SCENARIO(leaves_zombies_behind) {
    g.give("stone_sword");
    for (double x : {14., 22., 30.}) g.spawn(Zombie, {x + .5, 64, x == 22 ? -5.5 : 6.5}, 20);
    walkTo(g, 70, 0, 26); CHECK(g.health >= 17);
}
SCENARIO(runs_past_archer) { // Without building itself in while it is being shot at.
    g.give("stone_sword"); g.give("cobblestone", 32);
    g.spawn(Skeleton, {24.5, 64, 11.5}, 20);
    walkTo(g, 60, 0, 25); CHECK(!g.said("cover") && g.health >= 11);
}
SCENARIO(digs_on_without_stopping) { // Eight blocks of rock, two high.
    g.fill({4, 64, -8}, {11, 70, 8}, "stone"); g.give("iron_pickaxe");
    g.command("goto 14 0");
    CHECK(g.run(16, [&] { return Bot::get().mode() == Bot::Mode::Idle; })); unharmed(g);
}
SCENARIO(mines_the_ore_in_the_open_first) { // Closer, but under six blocks of ground, is slower.
    g.put({3, 57, 0}, "iron_ore"); g.put({12, 64, 1}, "iron_ore"); g.give("stone_pickaxe");
    g.command("mine iron_ore 1");
    CHECK(g.run(15, [&] { return g.at({12, 64, 1}) == "air"; })); finish(g, 10);
    CHECK(g.at({3, 57, 0}) == "iron_ore"); unharmed(g);
}
SCENARIO(survives_creeper) {
    g.give("iron_sword");
    g.spawn(Creeper, {9.5, 64, 1.5}, 20);
    mineBeside(g, 14);
}
SCENARIO(runs_from_creeper) { // Bare hands do not stop it in time.
    g.spawn(Creeper, {9.5, 64, 1.5}, 20);
    mineBeside(g, 14);
}
SCENARIO(archer_out_of_reach) { // Up on a tower: mine what is somewhere else.
    g.give("iron_sword"); g.give("cobblestone", 32);
    g.fill({17, 64, -12}, {19, 71, -10}, "bedrock"); g.put({18, 70, -11}, "air"); g.put({18, 71, -11}, "air");
    g.fill({17, 71, -12}, {19, 71, -10}, "air");
    g.spawn(Skeleton, {18.5, 70, -10.5}, 20);
    g.fill({-14, 64, 0}, {-14, 64, 3}, "coal_ore");
    mineBeside(g, 8);
}
SCENARIO(survives_skeleton) {
    g.give("iron_sword");
    g.spawn(Skeleton, {11.5, 64, -9.5}, 20);
    mineBeside(g, 8); CHECK(g.near(64, Skeleton).empty());
}
SCENARIO(gives_up_on_zombie_below) { // In a hole it can be seen but not reached, and it cannot come up.
    g.give("iron_sword"); g.give("cooked_beef", 4);
    g.fill({8, 60, -1}, {10, 63, 1}, "air"); g.spawn(Zombie, {9.5, 60, .5}, 20);
    mineBeside(g, 14); CHECK(g.seconds() < 40);
}
SCENARIO(ignores_neutral_mobs) { // Hitting one would bring the whole group.
    g.give("iron_sword");
    for (int z : {-2, 1, 4}) { g.spawn(ZombiePigman, {10.5, 64, z + .5}, 20); g.spawn(Enderman, {8.5, 64, z + .5}, 40); }
    mineBeside(g, 20);
    for (int type : {ZombiePigman, Enderman}) for (auto* e : g.near(64, type)) CHECK(!e->angry);
}
SCENARIO(outruns_zombies) { // Travelling at night: no stop for what is behind.
    g.give("iron_sword");
    for (int i = 0; i < 6; ++i) g.spawn(Zombie, {12.5 + 14 * i, 64, i % 2 ? 7.5 : -6.5}, 20);
    g.command("goto 100 0");
    finish(g, 45);
    CHECK(atXZ(g, 100, 0)); CHECK(g.health >= 11);
}
SCENARIO(craft_wooden_pickaxe) {
    g.give("oak_log", 6);
    g.command("supply wooden_pickaxe 1");
    g.run(60, [&] { return g.count("wooden_pickaxe") > 0; });
    CHECK(g.count("wooden_pickaxe") == 1); unharmed(g);
}
static void makesPickaxe(Game& g, double seconds) {
    g.give("oak_log", 6);
    g.command("supply wooden_pickaxe 1");
    g.run(seconds, [&] { return g.count("wooden_pickaxe") > 0; });
    CHECK(g.count("wooden_pickaxe") == 1); unharmed(g);
}
SCENARIO(craft_with_a_sheep_in_between) { // It gets the touch meant for the table: over its head, then.
    g.fill({-2, 64, -2}, {2, 67, 2}, "stone"); g.fill({0, 64, 0}, {0, 65, 0}, "air"); g.put({1, 65, 0}, "crafting_table");
    g.give("wooden_pickaxe"); g.give("cobblestone", 8); g.give("stick", 4);
    g.spawn(Sheep, {.7, 64, .5}, 8).body.width = .5;
    g.command("supply stone_pickaxe 1");
    CHECK(g.run(60, [&] { return g.count("stone_pickaxe") > 0; }));
}
SCENARIO(craft_with_a_full_bag) { // No recipe shows whose result has nowhere to go.
    g.give("oak_log", 2); g.give("cobblestone", 40);
    for (int i = 0; i < 6; ++i) g.give("cobblestone", 64);
    for (const char* item : {"arrow", "string", "flint", "gravel", "dirt", "sand", "coal", "bone", "feather", "raw_gold", "raw_iron", "porkchop",
                             "beef", "mutton", "chicken", "bucket", "shield", "bow", "compass", "clock", "paper", "book", "sugar", "egg", "wheat",
                             "apple", "bread", "leather"}) if (g.slots[35].count == 0) g.give(item);
    CHECK(g.slots[35].count > 0);
    g.command("supply wood_planks 4");
    CHECK(g.run(90, [&] { return g.count("oak_planks") >= 4; }));
}
static void fillBag(Game& g) { // Things the bot keeps, but for one stack.
    for (const char* item : {"arrow", "string", "flint", "coal", "raw_gold", "raw_iron", "bucket", "shield", "bow", "compass", "clock", "paper",
                             "book", "sugar", "egg", "wheat", "apple", "leather", "gold_ingot", "blaze_rod", "ender_pearl", "crafting_table",
                             "diamond", "emerald", "redstone", "lapis_lazuli", "quartz", "glowstone_dust", "slime_ball", "gunpowder"})
        if (g.slots[35].count == 0) g.give(item);
    while (g.slots[35].count == 0) g.give("cobblestone", 64);
}
SCENARIO(craft_in_a_narrow_hole) { // What is thrown away there lands at the feet and comes back.
    g.fill({-3, 64, -3}, {3, 67, 3}, "stone"); g.fill({0, 64, 0}, {0, 65, 0}, "air");
    g.give("iron_pickaxe"); g.give("oak_log", 2); g.give("cobblestone", 64); g.give("warped_nylium", 17); fillBag(g);
    g.command("supply wood_planks 4");
    CHECK(g.run(240, [&] { return g.count("oak_planks") >= 4; })); unharmed(g);
}
SCENARIO(tidies_with_a_stack_in_both_places) { // The one in the hotbar is all there is to throw; none is "brought" for ever.
    g.fill({-20, 60, -20}, {20, 63, 20}, "stone");
    g.give("diamond_pickaxe"); g.give("cobblestone", 64); g.give("cobblestone", 64); g.give("cobblestone", 64); g.give("cobblestone", 64); fillBag(g);
    g.slots[33] = g.slots[34] = {}; // Little room, but some.
    g.put({9, 63, 0}, "melon_block"); g.command("mine melon_block 1");
    CHECK(g.run(60, [&] { return g.mined >= 1 && Bot::get().mode() == Bot::Mode::Idle; })); unharmed(g);
}
SCENARIO(makes_room_from_the_bag_to_craft) { // Nothing on the hotbar can go, but what lies in the bag can.
    for (const char* item : {"cooked_beef", "iron_sword", "bucket", "birch_log", "diamond_pickaxe", "coal", "shield"}) g.give(item);
    g.give("blaze_powder", 20); g.give("torch", 3);
    g.command("supply ender_eye 4"); g.step(); // What comes now was not the player's.
    g.give("ender_pearl", 16); g.give("ender_pearl", 4);
    for (int n = 0; n < 2; ++n) g.give("netherrack", 64);
    fillBag(g); for (int n = 9; n < 36; ++n) if (g.slots[std::size_t(n)].count == 0) g.slots[std::size_t(n)] = {"netherrack", 64};
    CHECK(g.run(90, [&] { return g.count("ender_eye") >= 4; })); unharmed(g);
}
SCENARIO(comes_back_for_its_things) { // It dies on the way: back there, everything picked up, and on.
    g.respawns = true;
    for (int x = 0; x < 4; ++x) g.fill({60 + x * 3, 64, 0}, {60 + x * 3, 68, 0}, "oak_log");
    g.give("iron_sword"); g.give("iron_pickaxe"); g.give("cooked_beef", 9); g.give("cobblestone", 20); g.armor[1] = {"iron_chestplate", 1};
    g.command("supply oak_log 12");
    CHECK(g.run(60, [&] { return g.count("oak_log") >= 3; }));
    const auto had = g.count("oak_log");
    g.health = 0; g.step(); CHECK(g.deaths == 1);
    CHECK(g.run(20, [&] { return g.said("press Respawn"); }));
    CHECK(g.run(90, [&] { return g.said("Your things are back"); }));
    CHECK(g.count("iron_sword") == 1); CHECK(g.count("cooked_beef") == 9); CHECK(g.count("oak_log") >= had);
    CHECK(g.run(120, [&] { return g.count("oak_log") >= 12; })); CHECK(g.deaths == 1);
}
SCENARIO(swims_after_its_things) { // It died in a lake, and everything drifts on the water.
    g.respawns = true; g.fill({18, 58, -8}, {34, 63, 8}, "water");
    g.give("iron_sword"); g.give("iron_pickaxe"); g.give("cooked_beef", 9); g.give("shield"); g.armor[1] = {"iron_chestplate", 1};
    for (int x = 0; x < 4; ++x) g.fill({42 + x * 3, 64, 0}, {42 + x * 3, 68, 0}, "oak_log");
    g.command("supply oak_log 12"); CHECK(g.run(60, [&] { return g.body.at.x > 25; }));
    g.health = 0; g.step(); CHECK(g.deaths == 1);
    CHECK(g.run(120, [&] { return g.said("Your things are back"); }));
    for (const char* item : {"iron_sword", "iron_pickaxe", "shield", "iron_chestplate"}) CHECK(g.count(item) == 1);
    CHECK(g.count("cooked_beef") == 9); CHECK(g.deaths == 1);
}
SCENARIO(waits_for_the_day_without_armor) { // Archers all over the surface, and everything lies a hundred blocks off.
    g.respawns = true; g.tick = 15000;
    g.give("iron_sword"); g.give("iron_pickaxe"); g.give("cooked_beef", 9); g.give("iron_chestplate");
    g.command("goto 90 64 0"); CHECK(g.run(60, [&] { return g.body.at.x > 80; }));
    g.health = 0; g.step(); CHECK(g.deaths == 1);
    CHECK(g.run(30, [&] { return g.said("Sheltered until it is day"); })); CHECK(g.said("Night has fallen, as the game says"));
    CHECK(g.run(500, [&] { return g.said("Your things are back"); })); CHECK(!g.night()); CHECK(g.count("iron_chestplate") == 1); CHECK(g.deaths == 1);
}
SCENARIO(waits_for_the_night_to_hunt_pearls) { // By day no enderman is about: no use walking for miles.
    g.tick = 22000; g.give("iron_sword"); g.give("iron_pickaxe"); g.give("cobblestone", 32); g.give("cooked_beef", 9);
    g.command("hunt ender_pearl 1");
    CHECK(g.run(150, [&] { return g.said("Sheltered until it is night"); })); CHECK(!g.night());
    CHECK(g.run(900, [&] { return g.said("It is night; going on"); })); CHECK(g.night());
    for (int i = 0; i < 8; ++i) g.spawn(Enderman, {g.body.at.x + 10 + i * 3, 64, g.body.at.z + 8}, 40);
    CHECK(g.run(240, [&] { return g.count("ender_pearl") > 0; })); CHECK(g.deaths == 0);
}
SCENARIO(tells_the_night_by_its_monsters) { // Nothing to read: then those who would burn by day.
    g.respawns = true; g.tick = 15000; g.darkKnown = false;
    g.give("iron_sword"); g.give("iron_pickaxe"); g.give("cooked_beef", 9); g.give("iron_chestplate");
    g.spawn(Skeleton, {60.5, 64, 34.5}, 20);
    g.command("goto 90 64 0"); CHECK(g.run(60, [&] { return g.body.at.x > 80; })); CHECK(g.said("Night has fallen, going by the monsters"));
    g.health = 0; g.step(); CHECK(g.deaths == 1);
    CHECK(g.run(30, [&] { return g.said("Sheltered until it is day"); }));
    CHECK(g.run(620, [&] { return g.said("Your things are back"); })); CHECK(!g.night()); CHECK(g.deaths == 1);
}
SCENARIO(does_not_go_back_for_stone_tools) { // Two archers wait there; new ones are made sooner.
    g.respawns = true;
    for (int x = 0; x < 4; ++x) g.fill({-9 - x * 3, 64, 2}, {-9 - x * 3, 68, 2}, "oak_log");
    g.give("stone_pickaxe"); g.give("stone_sword"); g.give("cobblestone", 20); g.command("goto 60 64 0"); g.run(12, [] { return false; });
    g.command("supply iron_pickaxe 1"); g.run(3, [] { return false; });
    g.health = 0; g.step(); CHECK(g.deaths == 1); for (int i = 0; i < 2; ++i) g.spawn(Skeleton, {g.body.at.x + 55, 64, 3.5 + 4 * i}, 20);
    CHECK(g.run(30, [&] { return g.said("Nothing of value was lost"); })); CHECK(g.run(120, [&] { return g.count("stone_pickaxe") >= 1; })); CHECK(g.deaths == 1);
}
SCENARIO(portal_keeps_away_from_lava) { // A lake right behind the rock that would have to go.
    netherKit(g); g.give("obsidian", 10);
    g.fill({-12, 64, -12}, {12, 72, 12}, "stone"); g.fill({-1, 64, 0}, {1, 65, 0}, "air"); g.fill({-3, 64, 2}, {3, 66, 5}, "lava");
    g.command("endprep"); CHECK(g.run(150, [&] { return g.dimension == 1; })); unharmed(g);
}
SCENARIO(is_not_shot_again_and_again_where_it_wakes_up) { // Bare hands, and an archer who sees the place.
    g.respawns = true;
    for (int x = 0; x < 3; ++x) g.fill({9 + x * 3, 64, 2}, {9 + x * 3, 68, 2}, "oak_log");
    g.command("supply stone_pickaxe 1"); g.run(2, [&] { return false; });
    g.spawn(Skeleton, {-4.5, 64, 8.5}, 20); g.health = 0; g.step(); CHECK(g.deaths == 1);
    CHECK(g.run(200, [&] { return g.count("stone_pickaxe") >= 1 || g.deaths > 2; })); CHECK(g.deaths <= 2);
}
SCENARIO(wakes_up_after_a_death_in_the_hole) { // It went on resting where it was not any more, under fire.
    g.respawns = true;
    for (int x = 0; x < 3; ++x) g.fill({29 + x * 3, 64, 2}, {29 + x * 3, 68, 2}, "oak_log");
    g.give("cobblestone", 8); g.give("cooked_beef", 6); g.health = 8; g.hunger = 16;
    g.command("supply stone_pickaxe 1"); CHECK(g.run(40, [&] { return g.said("Sheltered; recovering"); }));
    g.health = 0; g.step(); CHECK(g.deaths == 1); g.spawn(Skeleton, {-6.5, 64, 6.5}, 20);
    CHECK(g.run(300, [&] { return g.count("stone_pickaxe") >= 1 || g.deaths > 2; })); CHECK(g.deaths <= 2);
}
static void hills(Game& g) { // Up and down in steps of one block.
    for (int x = 4; x < 200; ++x) { const int top = 63 + (x / 3 % 12 < 6 ? x / 3 % 12 : 12 - x / 3 % 12); g.fill({x, 60, -6}, {x, top, 6}, "stone"); }
}
SCENARIO(jumping_is_no_wound) { // Where the health cannot be read, no monster far and wide: neither its own jumps nor the player's.
    g.healthKnown = false; g.inputLag = 3; g.hitch = 7; hills(g); g.give("cooked_beef", 8); g.give("stone_pickaxe"); g.give("cobblestone", 8);
    g.thumb = true; g.run(15, [] { return false; }); g.thumb = false; g.run(2, [] { return false; });
    g.command("goto 190 64 0"); CHECK(g.run(200, [&] { return Bot::get().mode() == Bot::Mode::Idle; }));
    CHECK(g.feet().x >= 188); CHECK(!g.said("adly hurt")); CHECK(!g.said("Digging in")); unharmed(g);
}
SCENARIO(blows_count_without_the_health) { // Somebody is there to deal them.
    g.healthKnown = false; g.give("cooked_beef", 8); g.spawn(Zombie, {7.5, 64, .5}, 20);
    CHECK(g.run(6, [&] { return g.health < 18; })); g.run(.3, [] { return false; }); g.command("status"); g.step();
    CHECK(!g.said("about 20 by estimate"));
}
SCENARIO(closes_the_hole_before_it_eats) { // It ate first, and dug on with the food in its hand: stone gives no lid that way.
    g.fill({-10, 55, -10}, {60, 63, 10}, "stone");
    g.give("stone_pickaxe"); g.give("cooked_beef", 6); g.health = 9; g.hunger = 11; g.saturation = 0;
    g.command("goto 60 64 0"); CHECK(g.run(20, [&] { return g.said("Digging in to recover"); }));
    const int meals = g.count("cooked_beef");
    CHECK(g.run(10, [&] { return g.said("Sheltered; recovering"); })); CHECK(g.count("cooked_beef") == meals);
    CHECK(g.run(60, [&] { return g.health >= 19; }));
}
SCENARIO(stops_in_the_hole_when_told_to) { // Whoever says stop gets the controls back.
    g.give("cobblestone", 8); g.give("cooked_beef", 6); g.health = 8; g.hunger = 16;
    g.command("goto 60 64 0"); CHECK(g.run(40, [&] { return g.said("Sheltered; recovering"); }));
    g.command("stop"); const auto at = g.feet(); g.run(20, [&] { return false; }); CHECK(g.feet() == at);
}
SCENARIO(makes_tools_before_the_long_way_back) { // It lies deep down: with bare hands that takes for ever.
    g.respawns = true;
    g.fill({-40, 20, -40}, {40, 62, 40}, "stone"); g.fill({-1, 30, 29}, {1, 32, 31}, "air"); g.put({0, 30, 32}, "diamond_ore");
    for (int x = 0; x < 3; ++x) g.fill({8 + x * 3, 64, 0}, {8 + x * 3, 68, 0}, "oak_log");
    g.start = V{.5, 64, .5}; g.place(.5, 30, 30.5);
    g.give("iron_pickaxe"); g.give("cooked_beef", 9); g.give("bow"); g.give("iron_ingot", 5);
    g.command("supply diamond 1"); g.step(); g.step(); g.health = 0; g.step(); CHECK(g.deaths == 1);
    CHECK(g.run(60, [&] { return g.said("A few tools first"); }));
    CHECK(g.run(400, [&] { return g.count("bow") == 1; })); CHECK(g.said("Your things are back") || g.run(20, [&] { return g.said("Your things are back"); }));
    CHECK(g.run(90, [&] { return g.count("diamond") >= 1; })); CHECK(g.deaths == 1);
}
SCENARIO(food_makes_room_when_all_else_is_precious) { // Five meals less, and everything else can be thrown from the bag.
    for (const char* item : {"diamond_pickaxe", "iron_sword", "iron_boots", "shield"}) g.give(item);
    g.give("cooked_porkchop", 7); g.give("cooked_mutton", 5); g.give("blaze_powder", 20);
    g.command("supply ender_eye 4"); g.step();
    g.give("ender_pearl", 16); g.give("ender_pearl", 4);
    for (std::size_t n = 9; n < 36; ++n) if (g.slots[n].count == 0) g.slots[n] = {n % 2 ? "netherrack" : "cobblestone", 64};
    CHECK(g.run(120, [&] { return g.count("ender_eye") >= 4; })); CHECK(g.count("cooked_porkchop") == 7); unharmed(g);
}
SCENARIO(climbs_out_to_look_for_wood) { // Deep below, a tunnel leads past no trees at all.
    g.fill({-60, 5, -60}, {60, 62, 60}, "stone"); g.fill({-2, 10, -2}, {2, 12, 2}, "air");
    for (int x : {-26, 26}) for (int z : {-26, 26}) g.fill({x, 64, z}, {x, 68, z}, "oak_log");
    g.place(.5, 10, .5); g.give("iron_pickaxe"); g.give("cobblestone", 40);
    g.command("mine oak_log 2");
    CHECK(g.run(240, [&] { return g.count("oak_log") >= 2; })); unharmed(g);
}
SCENARIO(leaves_a_heap_it_cannot_carry) { // Whatever it throws away, something else jumps into the free slot.
    g.fill({-30, 64, -30}, {30, 68, 30}, "stone"); g.fill({-24, 64, 0}, {0, 65, 0}, "air"); // A tunnel, so the way on needs a pickaxe.
    g.fill({28, 64, 28}, {28, 68, 28}, "oak_log"); g.place(-23.5, 64, .5);
    g.command("goto 0 64 0"); CHECK(g.run(30, [&] { return Bot::get().mode() == Bot::Mode::Idle; }));
    for (const char* item : {"iron_sword", "bow", "shield", "bucket", "flint_and_steel", "cooked_beef", "crafting_table", "blaze_rod", "compass"}) g.give(item, item == std::string("cooked_beef") ? 5 : 1);
    g.command("supply oak_log 1"); g.step();
    fillBag(g); g.slots[20] = {"diamond_pickaxe", 1};
    for (int n = 0; n < 40; ++n) g.drop({.5, 64.2, .5}, {n % 2 ? "cobbled_deepslate" : "netherrack", 64});
    CHECK(g.run(300, [&] { return g.count("oak_log") >= 1; })); unharmed(g);
}
SCENARIO(dresses_first_when_its_hands_are_full) { // Naked after a death, the armor on the hotbar leaves no slot for the tools.
    g.fill({20, 64, 0}, {20, 68, 0}, "oak_log");
    for (const char* item : {"iron_helmet", "iron_chestplate", "iron_leggings", "shield", "bucket", "compass", "clock", "bow", "blaze_rod"}) g.give(item);
    g.command("supply oak_log 1"); g.step(); fillBag(g); g.slots[20] = {"diamond_pickaxe", 1}; g.slots[21] = {"iron_sword", 1};
    CHECK(g.run(90, [&] { return g.count("oak_log") >= 1; })); CHECK(g.armor[0].item == "iron_helmet"); CHECK(g.armor[2].item == "iron_leggings"); unharmed(g);
}
SCENARIO(gives_up_a_shovel_to_empty_the_bag) { // Heaps of gravel further down, but only good things at hand.
    const std::pair<const char*, int> bag[] = {{"shield", 1}, {"arrow", 64}, {"diamond_pickaxe", 1}, {"stone_shovel", 1}, {"iron_sword", 1}, {"bow", 1}, {"furnace", 1},
        {"cooked_chicken", 4}, {"bucket", 1}, {"gravel", 64}, {"gravel", 64}, {"crafting_table", 1}, {"stick", 2}, {"string", 9}, {"cobblestone", 3}, {"dirt", 21}, {"beef", 10},
        {"birch_log", 2}, {"leather", 4}, {"flint_and_steel", 1}, {"blaze_rod", 2}, {"feather", 1}, {"iron_pickaxe", 1}, {"chicken", 1}, {"nether_brick", 3}, {"oak_log", 3},
        {"cobbled_deepslate", 64}, {"netherrack", 64}, {"netherrack", 64}, {"cobblestone", 64}, {"cobblestone", 64}, {"cobblestone", 64}, {"golden_boots", 1}, {"ender_eye", 16}, {"gravel", 17}, {"coal", 2}};
    for (std::size_t i = 0; i < std::size(bag); ++i) g.slots[i] = {bag[i].first, bag[i].second};
    const char* worn[] = {"iron_helmet", "iron_chestplate", "iron_leggings", "iron_boots"};
    for (int i = 0; i < 4; ++i) g.armor[i] = {worn[i], 1}; // Nothing leaves the bag by itself.
    g.command("supply furnace 2"); CHECK(g.run(120, [&] { return g.count("furnace") >= 2; })); CHECK(g.said("making room with excess stone_shovel")); unharmed(g);
}
SCENARIO(goes_on_when_the_old_boots_have_no_place) { // The last slot is taken while the screen is open.
    g.fill({14, 64, 0}, {14, 68, 0}, "oak_log"); g.armor[3] = {"golden_boots", 1}; g.give("iron_boots"); g.give("iron_sword");
    g.command("supply oak_log 2"); CHECK(g.run(30, [&] { return g.said("Equipping armor before continuing: iron_boots") && g.screen != Screen::None; }));
    for (auto& slot : g.slots) if (!slot.count) slot = {"cobblestone", 64};
    CHECK(g.run(150, [&] { return g.count("oak_log") >= 2; })); CHECK(g.screen == Screen::None); unharmed(g);
}
SCENARIO(eats_melons) { // No animal far and wide.
    for (const BlockPos p : {BlockPos{18, 64, 3}, {20, 64, 4}, {19, 64, 6}, {22, 64, 2}}) g.put(p, "melon_block");
    g.give("wooden_sword"); g.hunger = 7; g.saturation = 0;
    g.command("supply food 2"); CHECK(g.run(90, [&] { return g.count("melon_slice") * 2 >= 12 && g.hunger >= 13; }));
    CHECK(g.run(60, [&] { return Bot::get().mode() == Bot::Mode::Idle; })); unharmed(g);
}
SCENARIO(bakes_bread_from_straw) {
    for (int x = 14; x < 17; ++x) g.put({x, 64, 9}, "hay_block");
    g.give("wooden_sword"); g.give("crafting_table"); g.command("supply food 4");
    CHECK(g.run(120, [&] { return g.count("bread") >= 4; })); unharmed(g);
}
SCENARIO(goes_back_to_the_melons_it_passed) {
    for (int x = 3; x < 7; ++x) g.put({x, 64, 12}, "melon_block");
    g.give("wooden_sword"); g.command("goto 80 64 0"); CHECK(g.run(60, [&] { return Bot::get().mode() == Bot::Mode::Idle; }));
    g.command("supply food 2"); CHECK(g.run(120, [&] { return g.count("melon_slice") >= 6; })); unharmed(g);
}
SCENARIO(cooks_instead_of_eating_it_raw) {
    g.give("wooden_sword"); g.give("cobblestone", 16); g.give("coal", 4); g.give("oak_planks", 8); g.give("crafting_table"); g.give("stone_pickaxe");
    g.give("beef", 2); g.hunger = 9; g.saturation = 0;
    g.command("supply food 6"); CHECK(g.run(90, [&] { return g.hunger >= 16; }));
    CHECK(!g.said("Raw meat eaten")); unharmed(g);
}
SCENARIO(eats_what_zombies_leave) {
    g.give("wooden_sword"); g.give("rotten_flesh", 5); g.hunger = 8; g.saturation = 0;
    g.command("goto 60 64 0"); CHECK(g.run(60, [&] { return Bot::get().mode() == Bot::Mode::Idle; })); CHECK(g.hunger >= 14); unharmed(g);
}
SCENARIO(walks_when_there_is_nothing_to_eat) {
    g.saturation = 0; g.command("goto 300 64 0"); CHECK(g.run(120, [&] { return Bot::get().mode() == Bot::Mode::Idle; }));
    CHECK(g.hunger >= 16); CHECK(g.said("walking instead of running")); unharmed(g); // It runs until its wounds would not heal any more.
}
SCENARIO(runs_with_food_in_the_bag) {
    g.give("cooked_beef", 6); g.command("goto 160 64 0"); CHECK(g.run(36, [&] { return Bot::get().mode() == Bot::Mode::Idle; })); unharmed(g);
}
SCENARIO(gets_food_in_the_middle_of_a_long_task) {
    for (int x = 16; x < 20; ++x) g.put({x, 64, 9}, "melon_block");
    for (int x = -20; x < -12; ++x) g.put({x, 64, -6}, "oak_log");
    g.give("stone_axe"); g.give("wooden_sword"); g.hunger = 7; g.saturation = 0;
    g.command("mine oak_log 8"); CHECK(g.run(200, [&] { return g.count("oak_log") >= 8; }));
    CHECK(g.said("food first, then on with")); CHECK(g.hunger >= 12); unharmed(g);
}
SCENARIO(takes_melons_along) { // Before there is need of them: not hungry, but nothing in the bag.
    for (int x = 8; x < 12; ++x) g.put({x, 64, 9}, "melon_block");
    for (int x = 34; x < 42; ++x) g.put({x, 64, -6}, "oak_log");
    g.command("mine oak_log 8"); CHECK(g.run(150, [&] { return g.count("oak_log") >= 8; }));
    CHECK(g.said("then on with mine oak_log")); CHECK(g.count("melon_slice") >= 12); unharmed(g);
}
SCENARIO(leaves_melons_alone_with_food_in_the_bag) {
    for (int x = 8; x < 12; ++x) g.put({x, 64, 9}, "melon_block");
    for (int x = 14; x < 22; ++x) g.put({x, 64, -6}, "oak_log");
    g.give("cooked_beef", 4); g.command("mine oak_log 8"); CHECK(g.run(60, [&] { return g.count("oak_log") >= 8; }));
    CHECK(!g.said("Melons grow here")); CHECK(g.count("melon_slice") == 0); unharmed(g);
}
SCENARIO(takes_melons_along_while_supplying) {
    for (int x = 6; x < 9; ++x) g.fill({x * 2, 64, -5}, {x * 2, 68, -5}, "jungle_log");
    for (int x = 20; x < 24; ++x) g.put({x, 64, 4}, "melon_block");
    g.command("supply stone_pickaxe 1"); CHECK(g.run(200, [&] { return g.count("stone_pickaxe") >= 1; }));
    CHECK(g.said("Taking along what grows here: melon_block")); CHECK(g.count("melon_slice") >= 12); unharmed(g);
}
SCENARIO(sees_melons_from_afar) {
    for (int x = 42; x < 46; ++x) g.put({x, 64, 10}, "melon_block");
    g.give("wooden_sword"); g.command("supply food 4"); CHECK(g.run(30, [&] { return g.count("melon_slice") >= 12; })); CHECK(g.said("Seen before: melon_block")); unharmed(g);
}
SCENARIO(knows_melons_by_name) {
    g.put({9, 64, 3}, "melon_stem"); g.put({12, 64, 3}, "melon_block"); g.put({12, 64, 6}, "melon_block");
    g.command("mine melancia 6"); CHECK(g.run(40, [&] { return g.count("melon_slice") >= 6; })); CHECK(g.at({9, 64, 3}) == "melon_stem"); unharmed(g);
}
SCENARIO(turns_aside_for_melons_on_its_way) {
    for (int x = 50; x < 54; ++x) g.put({x, 64, 8}, "melon_block");
    g.hunger = 13; g.saturation = 0; g.command("goto 120 64 0"); CHECK(g.run(90, [&] { return g.feet().x >= 118 && Bot::get().mode() == Bot::Mode::Idle; }));
    CHECK(g.said("then on with goto 120 64 0")); CHECK(g.hunger >= 14); CHECK(g.count("melon_slice") >= 6); unharmed(g);
}
SCENARIO(finds_its_way_through_a_jungle) { // Trunks with cocoa, bushes of leaves, hanging vines, and melons at the far end.
    unsigned luck = 7; const auto roll = [&](unsigned n) { luck = luck * 1103515245u + 12345u; return (luck >> 16) % n; };
    for (int x = 5; x < 62; ++x) for (int z = -16; z <= 16; ++z) {
        g.put({x, 74, z}, "jungle_leaves");
        switch (roll(11)) {
        case 0: g.fill({x, 64, z}, {x, 73, z}, "jungle_log"); if (roll(2)) { g.put({x + 1, 64 + int(roll(3)), z}, "cocoa"); g.put({x, 65, z + 1}, "cocoa"); } break;
        case 1: g.put({x, 64, z}, "jungle_leaves"); if (roll(2)) g.put({x, 65, z}, "jungle_leaves"); break;
        case 2: g.fill({x, 64 + int(roll(3)), z}, {x, 73, z}, "vine"); break;
        case 3: g.put({x, 64, z}, "fern"); break;
        case 4: g.fill({x, 64, z}, {x, 68, z}, "bamboo"); break;
        default: break;
        }
    }
    for (const BlockPos p : {BlockPos{56, 64, 3}, {57, 64, 5}, {58, 64, 2}, {55, 64, 6}}) { g.put(p, "melon_block"); g.put({p.x, 65, p.z}, "air"); }
    g.command("mine melon_block 9"); CHECK(g.run(150, [&] { return g.count("melon_slice") >= 9; })); unharmed(g);
}
SCENARIO(digs_in_to_recover) { // In the open, in the middle of the night.
    g.give("iron_sword"); g.give("stone_pickaxe"); g.give("stone_shovel"); g.give("cobblestone", 8); g.give("cooked_beef", 8);
    g.health = 8; g.hunger = 14; g.command("goto 60 64 0"); CHECK(g.run(20, [&] { return g.said("Sheltered; recovering"); }));
    CHECK(g.feet().y <= 61);
    g.spawn(Zombie, {g.body.at.x + 3, 64, g.body.at.z}, 20); g.spawn(Zombie, {g.body.at.x - 3, 64, g.body.at.z + 1}, 20);
    CHECK(g.run(60, [&] { return g.health >= 19; }));
    CHECK(g.run(15, [&] { return g.feet().y >= 64; })); // Out again without delay.
    CHECK(g.run(90, [&] { return Bot::get().mode() == Bot::Mode::Idle; })); CHECK(g.feet().x >= 58); CHECK(g.health > 8);
}
SCENARIO(does_not_wait_in_the_hole_for_nothing) { // Raw meat is kept to be cooked: without a meal nothing heals.
    g.give("stone_pickaxe"); g.give("cobblestone", 8); g.give("beef", 4); g.health = 9; g.hunger = 13; g.saturation = 0;
    g.command("goto 60 64 0"); CHECK(g.run(90, [&] { return Bot::get().mode() == Bot::Mode::Idle; })); CHECK(g.feet().x >= 58);
}
SCENARIO(digs_in_without_a_block_in_the_bag) {
    g.give("cooked_beef", 8); g.health = 8; g.hunger = 14;
    g.command("goto 60 64 0"); CHECK(g.run(30, [&] { return g.said("Sheltered; recovering"); }));
    CHECK(g.run(180, [&] { return Bot::get().mode() == Bot::Mode::Idle; })); CHECK(g.feet().x >= 58); CHECK(g.health >= 19); unharmed(g);
}
SCENARIO(starts_over_when_nothing_is_left) { // What it carried burnt.
    g.respawns = true;
    for (int x = 0; x < 3; ++x) g.fill({20 + x * 3, 64, 0}, {20 + x * 3, 68, 0}, "oak_log");
    g.give("iron_sword"); g.give("cobblestone", 20);
    g.command("supply oak_log 6");
    CHECK(g.run(60, [&] { return g.count("oak_log") >= 2; }));
    g.health = 0; g.step(); CHECK(g.deaths == 1);
    for (auto& e : g.entities) if (e->type == ItemType) e->health = 0;
    CHECK(g.run(180, [&] { return g.count("oak_log") >= 6; })); CHECK(g.said("Nothing left there")); CHECK(g.deaths == 1);
}
SCENARIO(better_boots_with_a_full_bag) { // Nowhere to put the old pair: no reason to stop everything.
    g.armor[3] = {"golden_boots", 1};
    g.give("iron_boots"); g.give("cobblestone", 64); g.give("netherrack", 64); g.give("oak_log", 2); fillBag(g);
    g.command("supply wood_planks 4");
    CHECK(g.run(60, [&] { return g.count("oak_planks") >= 4; })); unharmed(g);
}
SCENARIO(sees_the_armor_worn) { // Put on by the player.
    g.armor = {{{"iron_helmet", 1}, {"iron_chestplate", 1}, {"diamond_leggings", 1}, {"golden_boots", 1}}};
    g.give("iron_boots"); g.give("iron_leggings");
    g.command("supply iron_boots 1");
    CHECK(g.run(30, [&] { return g.said("supply complete"); }));
    CHECK(g.armor[3].item == "iron_boots"); CHECK(g.count("golden_boots") == 1); CHECK(g.armor[2].item == "diamond_leggings");
}
SCENARIO(smelts_beside_a_walled_furnace) { // It is seen, but no way leads to it: another one, then.
    g.fill({1, 63, -1}, {3, 66, 1}, "bedrock"); g.put({2, 64, 0}, "furnace");
    g.give("raw_iron", 2); g.give("coal", 4); g.give("cobblestone", 20); g.give("crafting_table"); g.give("wooden_pickaxe");
    g.command("supply iron_ingot 2");
    CHECK(g.run(150, [&] { return g.count("iron_ingot") >= 2; })); unharmed(g);
}
SCENARIO(carries_on_in_another_place) { // No room for a table on this islet. The player would walk off and resume.
    g.fill({-40, 60, -40}, {40, 63, 40}, "water"); g.fill({-1, 60, -1}, {1, 63, 1}, "bedrock"); g.fill({-1, 64, -1}, {1, 67, 1}, "bedrock");
    g.fill({0, 64, 0}, {0, 65, 0}, "air"); g.fill({1, 64, 0}, {1, 65, 0}, "air");
    g.give("oak_log", 6);
    g.command("supply wooden_pickaxe 1");
    CHECK(g.run(240, [&] { return g.count("wooden_pickaxe") > 0; }));
}
SCENARIO(craft_away_from_leaves) { // No table can stand on leaves: walk to firm ground.
    g.fill({-5, 63, -5}, {5, 63, 5}, "oak_leaves");
    makesPickaxe(g, 60);
}
SCENARIO(craft_behind_wall) { // The nearest ground is behind a wall, the way leads around it.
    g.fill({-6, 63, -9}, {6, 63, 9}, "oak_leaves");
    g.fill({-6, 64, -9}, {-3, 67, 9}, "bedrock"); g.fill({3, 64, -9}, {6, 67, 6}, "bedrock");
    g.fill({-6, 64, -9}, {6, 67, -9}, "bedrock"); g.fill({-6, 64, 9}, {6, 67, 9}, "bedrock");
    makesPickaxe(g, 60);
}
SCENARIO(craft_from_shallow_water) {
    g.fill({-5, 63, -5}, {5, 63, 5}, "water");
    makesPickaxe(g, 60);
}

}

static int runOne(const std::string& name, const Body_& body, bool verbose) {
    Game g; g.verbose = verbose;
    if (const char* lag = std::getenv("SIM_LAG")) g.inputLag = std::atoi(lag);
    std::string failure;
    try { body(g); g.run(.3, [] { return false; }); if (g.holdsInput() && idle()) failure = "keys still held after the task"; }
    catch (const std::exception& e) { failure = e.what(); }
    for (const auto& line : g.log) if (line.text.find("exception") != std::string::npos) failure = line.text;
    std::printf("%-26s %-6s %6.1f s  %5.0f blocks walked  %3d mined  slowest tick %5.1f ms%s%s\n", name.c_str(), failure.empty() ? "ok" : "FAILED",
                g.seconds(), g.travelled, g.mined, g.slowest, failure.empty() ? "" : "  ", failure.c_str());
    if (!failure.empty() && !verbose) {
        const std::size_t from = g.log.size() > 12 ? g.log.size() - 12 : 0;
        for (std::size_t i = from; i < g.log.size(); ++i) std::printf("    %.1f s  %s\n", g.log[i].tick / 20., g.log[i].text.c_str());
    }
    std::fflush(stdout); std::cout.flush();
    return failure.empty() ? 0 : 1;
}

int main(int argc, char** argv) {
    std::vector<std::pair<std::string, Body_>> chosen;
    for (const auto& s : scenarios()) {
        bool wanted = argc < 2;
        for (int i = 1; i < argc; ++i) wanted |= s.first.starts_with(argv[i]);
        if (wanted) chosen.push_back(s);
    }
    if (chosen.empty()) { std::cerr << "no such scenario\n"; return 2; }
    if (chosen.size() == 1) return runOne(chosen[0].first, chosen[0].second, argc > 1);
    // The bot is a singleton, so every scenario gets a process of its own.
    const unsigned lanes = std::max(1u, std::min(4u, std::thread::hardware_concurrency()));
    std::map<pid_t, std::size_t> running;
    int failed = 0; std::size_t next = 0;
    std::fflush(stdout);
    while (next < chosen.size() || !running.empty()) {
        while (next < chosen.size() && running.size() < lanes) {
            const pid_t child = fork();
            if (child < 0) { std::perror("fork"); return 2; }
            if (!child) _exit(runOne(chosen[next].first, chosen[next].second, false));
            running[child] = next++;
        }
        int status = 0; const pid_t done = wait(&status);
        if (done < 0) break;
        if (!WIFEXITED(status) || WEXITSTATUS(status)) {
            ++failed;
            if (!WIFEXITED(status) || WEXITSTATUS(status) > 1) std::printf("%-26s CRASHED\n", chosen[running[done]].first.c_str());
        }
        running.erase(done);
    }
    std::printf("%zu scenarios, %d failed\n", chosen.size(), failed);
    return failed ? 1 : 0;
}
