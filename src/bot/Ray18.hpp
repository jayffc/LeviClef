#pragma once
#include <cmath>
#include <algorithm>
#include <string_view>
#include "levibatone/sdk/Types.hpp"
#include "PlayerPosition.hpp"
namespace levibatone::bot::v18 {
struct Hit {sdk::BlockPos pos{}; int face=-1; bool valid=false; bool uncertain=false;};
template<class Air> Hit ray(sdk::Vec3 eye,sdk::Vec2 rot,Air air,float reach=4.f){
    constexpr Hit uncertain{{},-1,false,true};
    if(!usablePlayerPosition(eye)||!std::isfinite(rot.x)||!std::isfinite(rot.y)||!std::isfinite(reach)||reach<0)
        return uncertain;
    constexpr double rad=3.14159265358979323846/180.;
    const double p=rot.x*rad,y=rot.y*rad;
    const double o[3]={eye.x,eye.y,eye.z}, d[3]={-std::sin(y)*std::cos(p),-std::sin(p),std::cos(y)*std::cos(p)};
    int c[3],step[3];double t[3],dt[3];
    for(int i=0;i<3;++i){c[i]=int(std::floor(o[i]));step[i]=d[i]>=0?1:-1;
        if(std::abs(d[i])<1e-9){t[i]=dt[i]=1e30;continue;}
        t[i]=((step[i]>0?c[i]+1.:c[i])-o[i])/d[i];dt[i]=std::abs(1./d[i]);}
    if(!air({c[0],c[1],c[2]}))return uncertain;
    const int low[3]={4,0,2},high[3]={5,1,3};
    for(int n=0;n<32;++n){int a=t[0]<=t[1]&&t[0]<=t[2]?0:t[1]<=t[2]?1:2;
        if(t[a]>reach)return {};
        for(int b=0;b<3;++b)if(b!=a&&std::abs(t[a]-t[b])<1e-6)return uncertain;
        c[a]+=step[a];t[a]+=dt[a];sdk::BlockPos q{c[0],c[1],c[2]};
        if(!air(q))return {q,step[a]>0?low[a]:high[a],true};}
    return uncertain;
}
inline int breakBudget(const std::string_view n){
    if(n=="obsidian"||n=="crying_obsidian"||n=="ancient_debris")return 1000;
    if(n.starts_with("deepslate_")||n=="deepslate"||n.ends_with("_ore"))return 500;
    return 320;
}
}
