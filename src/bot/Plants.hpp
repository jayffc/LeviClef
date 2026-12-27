#pragma once
#include <string_view>
namespace levibatone::bot {
// Plants without collision, by current Bedrock block id. An id missing here is
// treated as a full block, so the bot walks around it or tries to stand on it.
inline bool smallPlant(std::string_view n){
    if(n.ends_with("_tulip"))return true;
    for(auto k:{"short_grass","tall_grass","tallgrass","grass","fern","large_fern","deadbush","dead_bush",
                "short_dry_grass","tall_dry_grass","bush","red_shrub","firefly_bush","leaf_litter","wildflowers","pink_petals",
                "yellow_flower","red_flower","double_plant","dandelion","golden_dandelion","poppy","blue_orchid",
                "allium","azure_bluet","oxeye_daisy","cornflower","lily_of_the_valley","torchflower","sunflower",
                "lilac","rose_bush","peony","closed_eyeblossom","open_eyeblossom","cactus_flower",
                "crimson_roots","warped_roots","nether_sprouts","crimson_fungus","warped_fungus",
                "weeping_vines","twisting_vines","melon_stem","pumpkin_stem","small_dripleaf_block","pale_hanging_moss","resin_clump","mangrove_propagule"})
        if(n==k)return true;
    return false;
}
}
