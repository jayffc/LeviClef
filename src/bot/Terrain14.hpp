#pragma once
#include "World.hpp"
#include "Plants.hpp"
#include <optional>
#include <string>
#include <string_view>
namespace levibatone::bot::terrain14 {
inline std::string_view name(const auto& w, const BlockPos& p) {
    auto b=w.getBlock(p);auto n=b?static_cast<const sdk::Block*>(b)->fullName():nullptr;
    if(!n)return {};std::string_view v(*n);if(v.starts_with("minecraft:"))v.remove_prefix(10);return v;
}
inline bool leaves(std::string_view n){return n=="leaves"||n=="leaves2"||n.ends_with("_leaves");}
inline bool disposable(std::string_view n){
    return n=="snow_layer"||smallPlant(n);
}
// Where to aim at something that fills only part of its cell, and how exactly in
// degrees: a look past a flower digs up what stands behind it.
struct Partial{float height,tolerance;};
inline std::optional<Partial> partial(std::string_view n){
    if(n=="snow_layer"||World::isCropName(std::string(n)))return Partial{.0625f,.12f};
    for(auto k:{"leaf_litter","wildflowers","pink_petals","nether_sprouts","resin_clump"})if(n==k)return Partial{.03f,.12f};
    if(smallPlant(n))return Partial{.25f,1.f};
    return {};
}
inline bool falling(std::string_view n){
    return n=="sand"||n=="red_sand"||n=="gravel"||n.ends_with("concrete_powder");
}
// Set while the player is in the Nether: brickwork there is a fortress in the way, not somebody's house.
inline bool throughFortress=false;
// The same on the way to the End portal. Infested blocks stay where they are.
inline bool throughStronghold=false;
inline bool natural(std::string_view n){
    if(throughStronghold&&(n=="stone_bricks"||n=="stonebrick"||n=="mossy_stone_bricks"||n=="cracked_stone_bricks"||n=="chiseled_stone_bricks"))return true;
    if(throughFortress&&n.starts_with("nether_brick"))return true;
    if(disposable(n)||leaves(n)||n=="snow")return true;
    if(n.ends_with("_terracotta")&&!n.ends_with("_glazed_terracotta"))return true;
    for(auto k:{"stone","granite","diorite","andesite","deepslate","cobbled_deepslate","tuff","calcite","dirt","grass_block","coarse_dirt","cobblestone","netherrack","blackstone","basalt","smooth_basalt","end_stone",
                "sand","red_sand","gravel","sandstone","red_sandstone","clay","mud","podzol","mycelium","dirt_with_roots","rooted_dirt","moss_block","pale_moss_block","hardened_clay","dripstone_block",
                "soul_sand","soul_soil","crimson_nylium","warped_nylium"})if(n==k)return true;
    return false;
}
// Natural blocks that are just as often part of a wall.
inline bool building(std::string_view n){
    return n.ends_with("cobblestone")||n.ends_with("sandstone")||n.ends_with("terracotta")||n=="cobbled_deepslate"||n=="hardened_clay";
}
inline bool hazard(const auto& w,const BlockPos& p){
    auto c=w.classify(p);return c==World::Class::Liquid||c==World::Class::Dangerous||c==World::Class::Unknown;
}
inline bool fluidAdjacent(const auto& w,const BlockPos& p){
    static constexpr int ds[6][3]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    for(auto& d:ds)if(hazard(w,{p.x+d[0],p.y+d[1],p.z+d[2]}))return true;
    return false;
}
// How many loose blocks come down when the one at `p` is taken away, or -1 when
// there are too many or something else could follow them.
inline constexpr int kSettleTicks=12; // until the next loose block has come down
inline int looseAbove(const auto& w,const BlockPos& p){
    static constexpr int kMost=5;
    for(int n=0;n<=kMost;++n){
        const BlockPos q{p.x,p.y+1+n,p.z};
        if(!falling(name(w,q)))return n&&hazard(w,q)?-1:n;
        if(n==kMost)break;
        for(const BlockPos d:{BlockPos{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}})if(hazard(w,{q.x+d.x,q.y,q.z+d.z}))return -1;
    }
    return -1;
}
inline bool diggable(const auto& w,const BlockPos& p){
    auto klass=w.classify(p);auto id=name(w,p);
    if(!natural(id)||(klass!=World::Class::Solid&&!(klass==World::Class::Passable&&disposable(id))))return false;
    static constexpr int ds[6][3]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    for(auto& d:ds){BlockPos q{p.x+d[0],p.y+d[1],p.z+d[2]};auto c=w.classify(q);
        if(c==World::Class::Unknown||c==World::Class::Dangerous||c==World::Class::Liquid)return false;
    }return looseAbove(w,p)>=0;
}
inline bool burning(const auto& w,const BlockPos& p){const auto n=name(w,p);return n=="fire"||n=="soul_fire";}
// A vertical cut is a single-block descent, never an unverified shaft.
inline bool fullSupport26(const auto& w,const BlockPos& p){
    auto n=name(w,p);
    if(falling(n)){
        // Loose ground is only as good as what holds it up.
        for(int depth=1;depth<=4;++depth){
            const BlockPos below{p.x,p.y-depth,p.z};
            if(!w.canWalkOn(below))return false;
            if(!falling(name(w,below)))return true;
        }
        return true;
    }
    return !leaves(n)&&w.canWalkOn(p)&&(natural(n)||n=="bedrock"||n=="obsidian"||n=="ancient_debris"||n.ends_with("_ore"));
}
inline bool safeVertical26(const auto& w,const BlockPos& feet,const BlockPos& target){
    if(target.x!=feet.x||target.z!=feet.z||target.y!=feet.y-1)return false;
    if(w.classify(target)!=World::Class::Solid||fluidAdjacent(w,target))return false;
    const BlockPos support{target.x,target.y-1,target.z};
    if(!fullSupport26(w,support))return false;
    const auto above=name(w,feet);
    if(falling(above))return false;
    return !hazard(w,feet)&&!hazard(w,{feet.x,feet.y+1,feet.z});
}
}
