#pragma once
#include <optional>
#include <string_view>
namespace levibatone::bot {
// Overworld height worth digging towards when no ore is near.
inline std::optional<int> oreDepth(std::string_view ore) {
    if (ore.starts_with("deepslate_")) ore.remove_prefix(10);
    if (ore == "diamond_ore" || ore == "redstone_ore") return -53;
    if (ore == "gold_ore") return -16;
    if (ore == "lapis_ore") return 0;
    if (ore == "iron_ore") return 16;
    if (ore == "copper_ore") return 48;
    return {};
}
}
