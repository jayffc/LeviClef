#pragma once

#include "PlayerPosition.hpp"
#include "AimController.hpp"
#include "FoodSearch.hpp"
#include <cmath>
#include <optional>

namespace levibatone::bot {
inline std::optional<sdk::Vec3> crystalAimPoint(const World& world,sdk::Vec3 eye,sdk::Vec3 crystal){
    if(!usablePlayerPosition(eye)||!usablePlayerPosition(crystal))return {};
    crystal.y+=0.5f;
    const double dx=double(crystal.x)-eye.x,dy=double(crystal.y)-eye.y,dz=double(crystal.z)-eye.z;
    const double square=dx*dx+dy*dy+dz*dz;
    if(square<8.*8.||square>30.*30.||!huntSight(world,eye,crystal))return {};
    return crystal;
}

// Nominal full-draw Bedrock arrow. This model ignores drag and spread;
// it is an aim aid only, not evidence that a real shot will land.
inline std::optional<sdk::Vec2> crystalBowAim(const World& world,sdk::Vec3 eye,sdk::Vec3 target){
    if(!usablePlayerPosition(eye)||!usablePlayerPosition(target))return {};
    eye.y-=0.1f; // player arrow spawn offset
    const double dx=double(target.x)-eye.x,dz=double(target.z)-eye.z,dy=double(target.y)-eye.y;
    const double range=std::hypot(dx,dz);
    if(range<2.||range>30.||std::abs(dy)>30.)return {};
    constexpr double speed=3.,gravity=.05,speedSq=speed*speed,degree=180./3.14159265358979323846;
    const double discriminant=speedSq*speedSq-gravity*(gravity*range*range+2.*dy*speedSq);
    if(discriminant<0.)return {};
    const double slope=(speedSq-std::sqrt(discriminant))/(gravity*range);
    const double curvature=gravity*(1.+slope*slope)/(2.*speedSq);
    const int steps=static_cast<int>(std::ceil(range*4.));
    auto prior=eye;
    for(int step=1;step<=steps;++step){
        const double fraction=double(step)/steps,x=range*fraction;
        const sdk::Vec3 point{float(eye.x+dx*fraction),float(eye.y+slope*x-curvature*x*x),float(eye.z+dz*fraction)};
        if(!huntSight(world,prior,point))return {};
        prior=point;
    }
    return sdk::Vec2{static_cast<float>(-std::atan(slope)*degree),AimController::angles(eye,target).y};
}
// Look only for a nearby active exit signature. It can already exist in a
// previously completed world and does not prove who killed the dragon.
inline std::optional<BlockPos> nearbyEndExit(const World& world,const BlockPos& feet){
    constexpr BlockPos cardinal[]={{1,0,0},{-1,0,0},{0,0,1},{0,0,-1}};
    std::optional<BlockPos> best;
    int nearest=1000;
    for(int dy=-2;dy<=2;++dy)for(int dx=-5;dx<=5;++dx)for(int dz=-5;dz<=5;++dz){
        const BlockPos cell{feet.x+dx,feet.y+dy,feet.z+dz};
        const int range=dx*dx+dy*dy+dz*dz;
        if(range>=nearest||terrain14::name(world,cell)!="end_portal")continue;
        bool portalNeighbor=false,bedrockNeighbor=false;
        for(const auto& d:cardinal){
            const auto name=terrain14::name(world,{cell.x+d.x,cell.y,cell.z+d.z});
            portalNeighbor|=name=="end_portal";
            bedrockNeighbor|=name=="bedrock";
        }
        if(portalNeighbor&&bedrockNeighbor){best=cell;nearest=range;}
    }
    return best;
}

class EndRecon {
public:
    explicit EndRecon(sdk::Vec3 origin) : from(origin) {}
    bool observe(sdk::Vec3 position) {
        if(!usablePlayerPosition(from)||!usablePlayerPosition(position))return false;
        const double dx=double(position.x)-from.x,dy=double(position.y)-from.y,dz=double(position.z)-from.z;
        if(std::abs(dx)>96||std::abs(dz)>96||std::abs(dy)>96)return false;
        const double square=dx*dx+dy*dy+dz*dz;
        ++seen;
        if(!closest||square<best){best=square;closest=position;}
        return true;
    }
    int count()const{return seen;}
    std::optional<sdk::Vec3> nearest()const{return closest;}
    double nearestDistance()const{return closest?std::sqrt(best):0.;}
private:
    sdk::Vec3 from;
    int seen=0;
    double best=0.;
    std::optional<sdk::Vec3> closest;
};
}
