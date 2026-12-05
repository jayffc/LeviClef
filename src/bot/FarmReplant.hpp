#pragma once

#include <string_view>
namespace levibatone::bot {
struct ReplantRule { std::string_view item, support; };
inline ReplantRule replantRule(std::string_view crop){
    if(crop.starts_with("minecraft:"))crop.remove_prefix(10);
    if(crop=="wheat")return {"wheat_seeds","farmland"};
    if(crop=="carrots")return {"carrot","farmland"};
    if(crop=="potatoes")return {"potato","farmland"};
    if(crop=="beetroot"||crop=="beetroots")return {"beetroot_seeds","farmland"};
    if(crop=="nether_wart")return {"nether_wart","soul_sand"};
    return {}; // Crops with side attachment or other rules are not auto-replanted.
}
}
