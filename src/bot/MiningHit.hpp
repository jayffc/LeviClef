#pragma once
#include <cmath>
#include <algorithm>
#include <cstdint>
#include "levibatone/sdk/Types.hpp"
namespace levibatone::bot {
struct V9MiningHit { sdk::Vec3 position{}; std::uint8_t face=0; bool valid=false; };
// Entry intersection of eye-to-center segment with the full cube.
// The largest slab entry parameter determines the actual contacted face.
inline V9MiningHit v9MiningHit(const sdk::Vec3 &eye, const sdk::BlockPos &p) {
    const auto c=sdk::blockCenter(p);
    const float origin[3]={eye.x,eye.y,eye.z}, dest[3]={c.x,c.y,c.z};
    const float lo[3]={float(p.x),float(p.y),float(p.z)};
    const std::uint8_t lowFace[3]={4,0,2}, highFace[3]={5,1,3};
    float t=0.f; int axis=-1; std::uint8_t face=0;
    for(int i=0;i<3;++i) {
        if(!std::isfinite(origin[i]) || !std::isfinite(dest[i])) return {};
        const float d=dest[i]-origin[i];
        if(origin[i]<lo[i] || origin[i]>lo[i]+1.f) {
            if(std::abs(d)<1e-6f) return {};
            const bool lower=origin[i]<lo[i];
            const float entry=((lower?lo[i]:lo[i]+1.f)-origin[i])/d;
            if(entry>t) {t=entry; axis=i; face=lower?lowFace[i]:highFace[i];}
        }
    }
    if(axis<0 || t<0.f || t>1.f) return {};
    // Nudge slightly into the block to avoid floating-point boundary ambiguity.
    t=std::min(1.f,t+0.0001f);
    return {{origin[0]+t*(dest[0]-origin[0]),origin[1]+t*(dest[1]-origin[1]),origin[2]+t*(dest[2]-origin[2])},face,true};
}
}
