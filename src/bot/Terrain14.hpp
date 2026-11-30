#pragma once
#include "World.hpp"
#include <string_view>
namespace levibatone::bot::terrain14 {
inline std::string_view name(const World& w, const BlockPos& p) {
    auto b=w.getBlock(p);auto n=b?static_cast<const sdk::Block*>(b)->fullName():nullptr;
    if(!n)return {};std::string_view v(*n);if(v.starts_with("minecraft:"))v.remove_prefix(10);return v;
}
inline bool leaves(std::string_view n){return n=="leaves"||n=="leaves2"||n.ends_with("_leaves");}
inline bool disposable(std::string_view n){
    return n=="snow_layer"||n=="short_grass"||n=="tall_grass"||n=="tallgrass"||
        n=="grass"||n=="fern"||n=="large_fern"||n=="dead_bush"||n=="deadbush";
}
inline bool natural(std::string_view n){
    if(disposable(n)||leaves(n)||n=="snow")return true;
    for(auto k:{"stone","granite","diorite","andesite","deepslate","cobbled_deepslate","tuff","calcite","dirt","grass_block","coarse_dirt","cobblestone","netherrack","blackstone","basalt","smooth_basalt","end_stone"})if(n==k)return true;return false;
}
inline bool hazard(const World& w,const BlockPos& p){
    auto c=w.classify(p);return c==World::Class::Liquid||c==World::Class::Dangerous||c==World::Class::Unknown;
}
inline bool fluidAdjacent(const World& w,const BlockPos& p){
    static constexpr int ds[6][3]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    for(auto& d:ds)if(hazard(w,{p.x+d[0],p.y+d[1],p.z+d[2]}))return true;
    return false;
}
inline bool diggable(const World& w,const BlockPos& p){
    auto klass=w.classify(p);auto id=name(w,p);
    if(!natural(id)||(klass!=World::Class::Solid&&!(klass==World::Class::Passable&&disposable(id))))return false;
    static constexpr int ds[6][3]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    for(auto& d:ds){BlockPos q{p.x+d[0],p.y+d[1],p.z+d[2]};auto c=w.classify(q);
        if(c==World::Class::Unknown||c==World::Class::Dangerous||c==World::Class::Liquid)return false;
        if(d[1]==1){auto n=name(w,q);if(n=="sand"||n=="red_sand"||n=="gravel"||n.ends_with("concrete_powder"))return false;}
    }return true;
}
// A vertical cut is a single-block descent, never an unverified shaft.
inline bool fullSupport26(const World& w,const BlockPos& p){
    auto n=name(w,p);
    return !leaves(n)&&w.canWalkOn(p)&&(natural(n)||n=="bedrock"||n=="obsidian"||n=="ancient_debris"||n.ends_with("_ore"));
}
inline bool safeVertical26(const World& w,const BlockPos& feet,const BlockPos& target){
    if(target.x!=feet.x||target.z!=feet.z||target.y!=feet.y-1)return false;
    if(w.classify(target)!=World::Class::Solid||fluidAdjacent(w,target))return false;
    const BlockPos support{target.x,target.y-1,target.z};
    if(!fullSupport26(w,support))return false;
    const auto above=name(w,feet);
    if(above=="sand"||above=="red_sand"||above=="gravel"||above.ends_with("concrete_powder"))return false;
    return !hazard(w,feet)&&!hazard(w,{feet.x,feet.y+1,feet.z});
}
}
