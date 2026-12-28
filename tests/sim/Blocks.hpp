#pragma once
// Block and item facts used by the simulator. Kept apart from the bot's own
// tables on purpose: a mistake there should show up as a failing scenario.
#include <algorithm>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "Game.hpp"

namespace sim {

inline bool any(std::string_view n, std::initializer_list<std::string_view> names) {
    return std::find(names.begin(), names.end(), n) != names.end();
}
inline bool ends(std::string_view n, std::initializer_list<std::string_view> tails) {
    return std::any_of(tails.begin(), tails.end(), [&](auto tail) { return n.ends_with(tail); });
}
inline bool isAir(std::string_view n) { return n == "air"; }
inline bool isWater(std::string_view n) { return n == "water" || n == "flowing_water"; }
inline bool isLava(std::string_view n) { return n == "lava" || n == "flowing_lava"; }
inline bool isLiquid(std::string_view n) { return isWater(n) || isLava(n); }
inline bool isPlant(std::string_view n) {
    return any(n, {"short_grass", "tall_grass", "fern", "dandelion", "poppy", "deadbush", "wheat", "carrots", "potatoes",
                   "beetroot", "nether_wart", "reeds", "red_mushroom", "brown_mushroom"}) || ends(n, {"_sapling", "_tulip"});
}
inline bool isCrop(std::string_view n) { return any(n, {"wheat", "carrots", "potatoes", "beetroot", "nether_wart"}); }
inline bool isFlat(std::string_view n) { // No collision, needs support.
    return isPlant(n) || ends(n, {"torch", "rail", "_button", "_pressure_plate"}) || any(n, {"redstone_wire", "lever"});
}
inline bool replaceable(std::string_view n) {
    return isAir(n) || isLiquid(n) || any(n, {"short_grass", "tall_grass", "fern", "deadbush", "snow_layer", "fire", "vine", "melon_stem"});
}
inline bool falls(std::string_view n) { return any(n, {"sand", "red_sand", "gravel"}) || ends(n, {"concrete_powder"}); }
inline bool climbable(std::string_view n) { return any(n, {"ladder", "vine"}); }
inline bool opens(std::string_view n) { return any(n, {"crafting_table", "furnace", "lit_furnace", "chest", "barrel"}); }

inline std::vector<Box> collision(std::string_view n) {
    if (isAir(n) || isLiquid(n) || isFlat(n) || climbable(n) ||
        any(n, {"web", "fire", "portal", "end_portal", "snow_layer"})) return {};
    if (ends(n, {"_slab"})) return {{0,0,0,1,.5,1}};
    if (ends(n, {"_stairs"})) return {{0,0,0,1,.5,1}, {0,.5,0,1,1,.5}};
    if (n == "soul_sand") return {{0,0,0,1,.875,1}};
    if (any(n, {"farmland", "grass_path"})) return {{0,0,0,1,.9375,1}};
    if (ends(n, {"_carpet"})) return {{0,0,0,1,.0625,1}};
    if (n == "chest") return {{.0625,0,.0625,.9375,.875,.9375}};
    if (n == "bed") return {{0,0,0,1,.5625,1}};
    if (n == "cactus") return {{.0625,0,.0625,.9375,.9375,.9375}};
    if (n == "waterlily") return {{.0625,0,.0625,.9375,.09375,.9375}};
    if (ends(n, {"_door"})) return {{0,0,0,1,1,.1875}};
    if (ends(n, {"trapdoor"})) return {{0,0,0,1,.1875,1}};
    if (ends(n, {"fence", "_wall"})) return {{0,0,.375,1,1.5,.625}, {.375,0,0,.625,1.5,1}};
    if (ends(n, {"glass_pane", "iron_bars"})) return {{0,0,.4375,1,1,.5625}, {.4375,0,0,.5625,1,1}};
    return {{0,0,0,1,1,1}};
}
// What the crosshair can point at.
inline std::vector<Box> outline(std::string_view n) {
    if (isAir(n) || isLiquid(n) || any(n, {"portal", "end_portal", "fire"})) return {};
    if (isCrop(n)) return {{0,0,0,1,.9,1}};
    if (any(n, {"leaf_litter", "wildflowers", "pink_petals"})) return {{0,0,0,1,.0625,1}};
    if (isPlant(n) && (n.find("grass") != n.npos || ends(n, {"fern", "bush"}))) return {{.125,0,.125,.875,.8125,.875}};
    if (isPlant(n)) return {{.3125,0,.3125,.6875,.625,.6875}};
    if (ends(n, {"torch"})) return {{.4,0,.4,.6,.6,.6}};
    if (n == "snow_layer") return {{0,0,0,1,.125,1}};
    if (isFlat(n)) return {{0,0,0,1,.125,1}};
    auto boxes = collision(n);
    if (boxes.empty()) boxes = {{0,0,0,1,1,1}};
    for (auto& b : boxes) b.y1 = std::min(b.y1, 1.);
    return boxes;
}

struct Rock { double hardness; std::string_view tool; int tier; }; // tier 0 drops without a tool
inline Rock rock(std::string_view n) {
    if (n.starts_with("lit_")) n.remove_prefix(4);
    if (isFlat(n) || any(n, {"fire"})) return {0, "", 0};
    if (any(n, {"bedrock", "end_portal_frame", "portal", "end_portal", "barrier"})) return {-1, "", 9};
    if (ends(n, {"_leaves"})) return {.2, "hoe", 0};
    if (ends(n, {"_log", "_wood", "_planks", "_stem"}) || ends(n, {"_fence"})) return {2, "axe", 0};
    if (any(n, {"crafting_table", "chest", "barrel"})) return {2.5, "axe", 0};
    if (n == "melon_block") return {1, "axe", 0};
    if (n == "hay_block") return {.5, "hoe", 0};
    if (n == "wooden_door" || ends(n, {"_door"})) return {3, "axe", 0};
    if (any(n, {"dirt", "sand", "red_sand", "coarse_dirt", "soul_sand", "soul_soil", "farmland"})) return {.5, "shovel", 0};
    if (any(n, {"grass_block", "gravel", "clay", "mycelium", "podzol"})) return {.6, "shovel", 0};
    if (any(n, {"snow_layer"})) return {.1, "shovel", 1};
    if (n == "netherrack") return {.4, "pickaxe", 1};
    if (any(n, {"sandstone", "red_sandstone"})) return {.8, "pickaxe", 1};
    if (any(n, {"cobblestone", "stone_bricks", "cobblestone_wall"}) || ends(n, {"stone_slab"})) return {2, "pickaxe", 1};
    if (n == "deepslate") return {3, "pickaxe", 1};
    if (any(n, {"cobbled_deepslate", "furnace"})) return {3.5, "pickaxe", 1};
    if (any(n, {"obsidian", "crying_obsidian"})) return {50, "pickaxe", 4};
    if (n == "ancient_debris") return {30, "pickaxe", 4};
    if (ends(n, {"_ore"})) {
        const double h = n.starts_with("deepslate_") ? 4.5 : 3;
        if (h > 4) n.remove_prefix(10);
        if (any(n, {"diamond_ore", "gold_ore", "redstone_ore", "emerald_ore"})) return {h, "pickaxe", 3};
        if (any(n, {"iron_ore", "copper_ore", "lapis_ore"})) return {h, "pickaxe", 2};
        return {h, "pickaxe", 1};
    }
    if (ends(n, {"glass", "glass_pane"})) return {.3, "", 9};
    if (ends(n, {"_wool"})) return {.8, "", 0};
    if (n == "web") return {4, "sword", 1};
    if (any(n, {"ladder", "vine"})) return {.4, "", 0};
    return {1.5, "pickaxe", 1};
}

struct Tool { std::string_view kind; int tier = 0; double speed = 1; };
inline Tool tool(std::string_view item) {
    static constexpr struct { std::string_view name; int tier; double speed; } materials[] = {
        {"wooden_",1,2}, {"golden_",1,12}, {"stone_",2,4}, {"iron_",3,6}, {"diamond_",4,8}, {"netherite_",5,9}};
    for (const auto& m : materials) if (item.starts_with(m.name)) {
        const auto kind = item.substr(m.name.size());
        if (any(kind, {"pickaxe", "axe", "shovel", "hoe", "sword"})) return {kind, m.tier, m.speed};
    }
    return {"", 0, 1};
}
inline double damageOf(std::string_view item) {
    const auto t = tool(item);
    if (t.kind == "sword") return 4 + t.tier;
    if (item.ends_with("_spear")) return item.starts_with("stone") ? 2 : item.starts_with("iron") ? 3 : item.starts_with("diamond") ? 4 : 1; // A netherite one does 5.
    if (t.kind == "axe") return 3 + t.tier;
    if (t.kind == "pickaxe") return 2 + t.tier;
    return 1;
}

inline std::vector<Stack> drops(std::string_view n, int luck) {
    if (n.starts_with("lit_")) n.remove_prefix(4);
    if (any(n, {"grass_block", "farmland", "grass_path", "mycelium", "podzol"})) return {{"dirt", 1}};
    if (n == "stone") return {{"cobblestone", 1}};
    if (n == "deepslate") return {{"cobbled_deepslate", 1}};
    if (n == "gravel") return {{luck % 10 ? "gravel" : "flint", 1}};
    if (n == "melon_block") return {{"melon_slice", 3 + luck % 5}};
    if (ends(n, {"_leaves"})) return luck % 20 ? std::vector<Stack>{} : std::vector<Stack>{{"oak_sapling", 1}};
    if (ends(n, {"glass", "glass_pane"}) || any(n, {"tall_grass", "fern", "deadbush", "web", "vine", "snow_layer", "fire"})) return {};
    if (n == "short_grass") return luck % 8 ? std::vector<Stack>{} : std::vector<Stack>{{"wheat_seeds", 1}};
    if (n == "wheat") return {{"wheat", 1}, {"wheat_seeds", 1 + luck % 3}};
    if (n == "carrots") return {{"carrot", 2 + luck % 3}};
    if (n == "potatoes") return {{"potato", 2 + luck % 3}};
    if (n == "beetroot") return {{"beetroot", 1}, {"beetroot_seeds", 1 + luck % 3}};
    std::string_view ore = n;
    if (ore.starts_with("deepslate_")) ore.remove_prefix(10);
    if (ore == "coal_ore") return {{"coal", 1}};
    if (ore == "iron_ore") return {{"raw_iron", 1}};
    if (ore == "gold_ore") return {{"raw_gold", 1}};
    if (ore == "copper_ore") return {{"raw_copper", 2 + luck % 4}};
    if (ore == "diamond_ore") return {{"diamond", 1}};
    if (ore == "emerald_ore") return {{"emerald", 1}};
    if (ore == "redstone_ore") return {{"redstone", 4 + luck % 2}};
    if (ore == "lapis_ore") return {{"lapis_lazuli", 4 + luck % 6}};
    if (ore == "quartz_ore") return {{"quartz", 1}};
    return {{std::string(n), 1}};
}

inline int stackLimit(std::string_view item) {
    return !tool(item).kind.empty() || ends(item, {"_helmet", "_chestplate", "_leggings", "_boots", "_bucket"}) ||
           any(item, {"shield", "bow", "flint_and_steel"}) ? 1 : any(item, {"ender_pearl", "bucket"}) ? 16 : 64;
}
// The block an item becomes when used on a face, or nothing.
inline std::string placedBlock(std::string_view item) {
    if (item == "wheat_seeds") return "wheat";
    if (item == "carrot") return "carrots";
    if (item == "potato") return "potatoes";
    if (item == "beetroot_seeds") return "beetroot";
    if (item == "nether_wart") return "nether_wart";
    if (any(item, {"cobblestone", "stone", "dirt", "sand", "gravel", "netherrack", "blackstone", "basalt", "soul_sand", "soul_soil", "cobbled_deepslate", "deepslate", "glass",
                   "crafting_table", "furnace", "torch", "obsidian", "stone_bricks", "sandstone", "chest", "ladder", "tuff",
                   "andesite", "diorite", "granite", "hay_block"}) ||
        ends(item, {"_planks", "_log", "_wool", "_slab", "_stairs", "_concrete", "_terracotta", "_leaves", "_fence", "_sapling"}))
        return std::string(item);
    return {};
}
inline int nutrition(std::string_view item) {
    if (any(item, {"cooked_beef", "cooked_porkchop"})) return 8;
    if (any(item, {"cooked_mutton", "cooked_chicken"})) return 6;
    if (item == "bread") return 5;
    if (item == "apple") return 4;
    if (item == "carrot") return 3;
    if (item == "melon_slice") return 2;
    if (any(item, {"beef", "porkchop"})) return 3;
    if (any(item, {"mutton", "chicken"})) return 2;
    if (item == "rotten_flesh") return 4;
    return 0;
}
inline std::string smelted(std::string_view item) {
    if (item.starts_with("raw_")) return std::string(item.substr(4)) + "_ingot";
    if (any(item, {"beef", "porkchop", "mutton", "chicken"})) return "cooked_" + std::string(item);
    if (item == "ancient_debris") return "netherite_scrap";
    if (item == "cobblestone") return "stone";
    if (item == "sand") return "glass";
    return {};
}

}
