#pragma once

#include "PlayerPosition.hpp"
#include <cmath>
#include <optional>

namespace levibatone::bot {
struct EyeRay { double x,z,dx,dz; };
struct StrongholdEstimate { int x,z; };
inline constexpr int kPortalEyeReserve=12;
inline bool canSpendSurveyEye(int owned){return owned>kPortalEyeReserve;}

inline std::optional<EyeRay> eyeFlight(sdk::Vec3 first,sdk::Vec3 last){
    if(!usablePlayerPosition(first)||!usablePlayerPosition(last))return {};
    const double dx=double(last.x)-first.x,dz=double(last.z)-first.z;
    const double length=std::hypot(dx,dz);
    if(length<4.0||length>32.0)return {};
    return EyeRay{first.x,first.z,dx/length,dz/length};
}

inline std::optional<StrongholdEstimate> triangulateEyes(const EyeRay& a,const EyeRay& b){
    const double x=b.x-a.x,z=b.z-a.z;
    if(std::hypot(x,z)<32.0)return {};
    const double cross=a.dx*b.dz-a.dz*b.dx;
    if(!std::isfinite(cross)||std::abs(cross)<0.03)return {};
    const double alongA=(x*b.dz-z*b.dx)/cross;
    const double alongB=(x*a.dz-z*a.dx)/cross;
    // A backward intersection generally means different strongholds or noisy bearings.
    if(!std::isfinite(alongA)||!std::isfinite(alongB)||alongA<0||alongB<0||alongA>20000||alongB>20000)return {};
    const double tx=a.x+alongA*a.dx,tz=a.z+alongA*a.dz;
    if(!std::isfinite(tx)||!std::isfinite(tz)||std::abs(tx)>30000000||std::abs(tz)>30000000)return {};
    return StrongholdEstimate{int(std::lround(tx)),int(std::lround(tz))};
}

class EyeSurvey {
public:
    bool active()const{return armed;}
    void arm(){armed=true;age=missed=0;first.reset();last.reset();}
    void cancel(){armed=false;first.reset();last.reset();}
    const std::optional<sdk::Vec3>& lastPosition()const{return last;}
    const std::optional<StrongholdEstimate>& estimate()const{return savedEstimate;}
    struct Result { std::optional<EyeRay> ray; std::optional<StrongholdEstimate> estimate; };
    std::optional<Result> tick(std::optional<sdk::Vec3> position){
        if(!armed)return {};
        ++age;
        if(position&&usablePlayerPosition(*position)){
            if(!first)first=position;
            last=position;missed=0;
        }else if(first)++missed;
        if(age<240&&missed<5)return {};
        Result result;
        if(first&&last)result.ray=eyeFlight(*first,*last);
        if(result.ray){
            if(previous)result.estimate=triangulateEyes(*previous,*result.ray);
            if(result.estimate)savedEstimate=result.estimate;
            // Keep the old baseline rather than replacing it with a nearby repeat.
            if(!previous||std::hypot(previous->x-result.ray->x,previous->z-result.ray->z)>=32.0)
                previous=result.ray;
        }
        cancel();
        return result;
    }
private:
    bool armed=false;
    int age=0,missed=0;
    std::optional<sdk::Vec3> first,last;
    std::optional<EyeRay> previous;
    std::optional<StrongholdEstimate> savedEstimate;
};
}
