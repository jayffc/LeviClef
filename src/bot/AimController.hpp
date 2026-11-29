#pragma once
#include <algorithm>
#include <cmath>
#include "levibatone/sdk/Types.hpp"

namespace levibatone::bot {
// Bounded closed-loop rotation. Learns the two input axes from measured
// camera changes instead of assuming the native turn function uses our signs.
class AimController {
public:
    enum class State { Turning, Aligned, Failed };
    struct Step { State state; sdk::Vec2 delta; };
    static float wrap(float a) { return std::remainder(a, 360.f); }
    static bool finite(sdk::Vec2 a) { return std::isfinite(a.x) && std::isfinite(a.y); }
    static sdk::Vec2 error(sdk::Vec2 target, sdk::Vec2 current) {
        return {target.x-current.x, wrap(target.y-current.y)};
    }
    static sdk::Vec2 angles(sdk::Vec3 eye, sdk::Vec3 target) {
        constexpr float degrees = 180.f/3.14159265358979323846f;
        const float x=target.x-eye.x, y=target.y-eye.y, z=target.z-eye.z;
        return {std::clamp(-std::atan2(y,std::hypot(x,z))*degrees,-89.8f,89.8f),
                std::atan2(-x,z)*degrees};
    }
    static constexpr float tolerance=1.5f;
    // Reuse the measured response, never a pending observation from an old target.
    void resetTarget() {
        if(axis<2) { *this=AimController{}; return; }
        pending=false; tries=ticks=stagnant=aligned=recalibrations=0;
    }
    Step tick(sdk::Vec2 current, sdk::Vec2 desired, float threshold=tolerance) {
        if (!finite(current) || !finite(desired)) return fail();
        const auto e=error(desired,current);
        const float err=std::hypot(e.x,e.y);
        if (std::abs(e.x)<=threshold && std::abs(e.y)<=threshold) {
            pending=false; stagnant=0;
            if (++aligned>=2) return {State::Aligned,{0,0}};
            return {State::Turning,{0,0}};
        }
        aligned=0;
        if (++ticks>180) return fail();
        if (pending) {
            const auto observed=error(current,before);
            pending=false;
            if (axis<2) {
                // Probe only one native axis at a time; retry reversed if clipped.
                if (std::hypot(observed.x,observed.y)<0.02f) {
                    if (++tries>=4) return fail();
                } else {
                    const float v=axis==0 ? previous.x : previous.y;
                    columns[axis]={observed.x/v,observed.y/v};
                    if (!finite(columns[axis]) || std::hypot(columns[axis].x,columns[axis].y)>40.f) return fail();
                    ++axis; tries=0;
                }
            } else {
                if (err>=lastError-0.05f) {
                    if (++stagnant>=10) { if(++recalibrations>1)return fail(); axis=tries=stagnant=0; columns[0]={}; columns[1]={}; return {State::Turning,{0,0}}; }
                } else stagnant=0;
            }
        }
        if (axis<2) {
            // Small probe, then observe on the next tick. Reverse if needed.
            const float v=(tries%2 ? -1.f:1.f) * (tries>=2 ? 1.f:0.5f);
            return send(current, axis==0 ? sdk::Vec2{v,0}:sdk::Vec2{0,v},err);
        }
        const auto a=columns[0], b=columns[1];
        const float det=a.x*b.y-a.y*b.x;
        if (!std::isfinite(det) || std::abs(det)<0.0001f) return fail();
        // Invert measured 2x2 response; bound expected angular and native steps.
        float x=0.80f*(b.y*e.x-b.x*e.y)/det;
        float y=0.80f*(a.x*e.y-a.y*e.x)/det;
        const float scale=std::max({1.f,std::hypot(x,y)/12.f,0.80f*err/18.f});
        x/=scale; y/=scale;
        if (!finite({x,y})) return fail();
        return send(current,{x,y},err);
    }
private:
    Step fail() { pending=false; return {State::Failed,{0,0}}; }
    Step send(sdk::Vec2 current,sdk::Vec2 delta,float err) {
        before=current; previous=delta; lastError=err; pending=true;
        return {State::Turning,delta};
    }
    int axis=0,tries=0,ticks=0,stagnant=0,aligned=0,recalibrations=0;
    bool pending=false;
    float lastError=0;
    sdk::Vec2 before{0,0},previous{0,0},columns[2]{};
};
}
