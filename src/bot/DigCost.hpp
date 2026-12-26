#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <string_view>
#include "Pathfinder.hpp"
#include "SurvivalTasks.hpp"
#include "Terrain14.hpp"

namespace levibatone::bot {

inline double hardness(std::string_view block) {
    if (terrain14::leaves(block) || block == "snow") return .2;
    if (terrain14::disposable(block) || block.ends_with("moss_block")) return .1;
    if (block == "netherrack" || block.ends_with("_nylium")) return .4;
    if (block == "sandstone" || block == "red_sandstone" || block == "calcite") return .8;
    if (block == "cobblestone" || block.starts_with("nether_brick")) return 2;
    if (block == "deepslate" || block == "end_stone") return 3;
    if (block == "cobbled_deepslate") return 3.5;
    return v12::requirement(std::string(block)).kind == "pickaxe" ? 1.5 : .6;
}

// Game ticks to break natural terrain, aiming and checking included.
inline double digTicks(std::string_view block, const DigTools& tools) {
    constexpr std::array speed{1., 2., 4., 6., 8., 9.};
    const auto need = v12::requirement(std::string(block));
    const int tier = need.kind == "pickaxe" ? tools.pickaxe : need.kind == "shovel" ? tools.shovel :
                     need.kind == "axe" ? tools.axe : need.kind == "hoe" ? tools.hoe : 0;
    return 8 + std::ceil(hardness(block) * (tier >= need.minimum ? 30 : 100) / speed[std::clamp(tier, 0, 5)]);
}

}
