#pragma once
#include <string>
#include <vector>
namespace levibatone::bot {
// Preview of a hierarchical task tree. Assumes a fresh survival inventory.
inline std::vector<std::string> survivalPlan(const std::string &item) {
    if (item == "diamond_pickaxe") return {
        "1. Gather logs; craft planks, sticks and crafting table",
        "2. Craft wooden pickaxe; mine cobblestone",
        "3. Craft stone pickaxe and furnace; obtain fuel",
        "4. Mine iron ore; smelt 3 iron ingots",
        "5. Craft iron pickaxe; mine 3 diamonds",
        "6. Craft diamond pickaxe"};
    if (item == "iron_pickaxe") return {
        "1. Gather logs; craft planks, sticks and crafting table",
        "2. Craft wooden pickaxe; mine cobblestone",
        "3. Craft stone pickaxe and furnace; obtain fuel",
        "4. Mine iron ore; smelt 3 iron ingots",
        "5. Craft iron pickaxe"};
    return {"No plan for " + item, "Available: iron_pickaxe, diamond_pickaxe"};
}
}
