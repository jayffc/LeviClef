#pragma once

#include "InventoryProbe.hpp"
#include "levibatone/sdk/Types.hpp"

namespace levibatone::bot {
inline std::string_view buildBlockId(std::string_view id) {
    if(id.starts_with("minecraft:"))id.remove_prefix(10);
    return id;
}
inline bool sameBuildBlock(std::string_view actual,std::string_view wanted) {
    return buildBlockId(actual)==buildBlockId(wanted);
}
inline bool buildCellOccupiedByPlayer(const sdk::BlockPos& target,const sdk::BlockPos& feet) {
    return target.x==feet.x && target.z==feet.z && (target.y==feet.y || target.y==feet.y+1);
}
inline bool buildMaterialSelected(const v13::Snapshot& inventory,std::string_view wanted) {
    return v13::holding(inventory,buildBlockId(wanted));
}
}
