#pragma once

#include "PlayerPosition.hpp"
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
