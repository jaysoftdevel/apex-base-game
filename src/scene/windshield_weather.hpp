#pragma once

#include "view_bounds.hpp"

#include <algorithm>
#include <cmath>

namespace relay::scene_detail {

class WindshieldWeather {
public:
    void advance(float rain,float speed,float dt) {
        const float step=std::clamp(dt,0.f,.10f);
        rain=rf::clamp(rain);
        airSpeed_=rf::clamp(speed/55.f);
        const float wash=rain>coverage_?2.45f:.22f+.63f*airSpeed_;
        coverage_=rf::mix(coverage_,rain,-std::expm1(-step*wash));
        flowPhase_=std::fmod(flowPhase_+step*rf::mix(-1.3f,7.35f,airSpeed_)+64.f,64.f);

        if (rain>.035f) {
            wiperPhase_=std::fmod(std::max(0.f,wiperPhase_)+step*rf::mix(.47f,1.52f,rain),1.f);
        } else if (wiperPhase_>=0.f) {
            wiperPhase_+=step*.68f;
            if (wiperPhase_>=1.f) wiperPhase_=-1.f;
        }
    }

    rf::gfx::WindshieldRain effect(const std::array<float,4>& upper,const std::array<float,4>& lower,
                                  float crosswind) const {
        return {coverage_,flowPhase_,std::clamp(crosswind/28.f,-1.f,1.f),airSpeed_,wiperPhase_,upper,lower};
    }

private:
    float coverage_{},flowPhase_{},airSpeed_{};
    float wiperPhase_=-1.f;
};

inline gfx::WindshieldRain projectGlassRain(const WindshieldWeather& weather,const ViewBounds& view,
        const std::array<V3,4>& corners,const Mat4& pose,float nearPlane,V3 wind) {
    std::array<V3,4> eyeSpace{};
    for (std::size_t i=0;i<corners.size();++i) {
        const auto delta=rf::transformPoint(pose,corners[i])-view.origin;
        eyeSpace[i]={rf::dot(view.right,delta),rf::dot(view.up,delta),rf::dot(view.forward,delta)};
    }
    // A heavily raked windshield can extend behind the driver's eye. Project the
    // visible lower portion with a small margin above the screen for the rain field.
    const auto clip=[](V3& a,V3& b,const auto& distance) {
        const float d0=distance(a),d1=distance(b);
        if (d0<0.f && d1<0.f) return false;
        if (d0<0.f) a=rf::mix(a,b,d0/(d0-d1));
        if (d1<0.f) b=rf::mix(b,a,d1/(d1-d0));
        return true;
    };
    for (std::size_t side=0;side<2;++side) {
        auto& upper=eyeSpace[side];
        auto& lower=eyeSpace[side+2u];
        if (!clip(upper,lower,[&](V3 p){ return p.z-nearPlane; }) ||
            !clip(upper,lower,[&](V3 p){ return 1.36f*view.vertical*p.z-p.y; })) return {};
    }

    std::array<std::array<float,2>,4> projected{};
    for (std::size_t i=0;i<eyeSpace.size();++i) {
        const auto point=eyeSpace[i];
        projected[i]={.5f+.5f*point.x/(point.z*view.horizontal),.5f-.5f*point.y/(point.z*view.vertical)};
    }
    if (projected[0][0]>projected[1][0]) std::swap(projected[0],projected[1]);
    if (projected[2][0]>projected[3][0]) std::swap(projected[2],projected[3]);
    const auto edge=[&](std::size_t i) {
        return std::array{projected[i][0],projected[i][1],projected[i+1][0],projected[i+1][1]};
    };
    return weather.effect(edge(0),edge(2),rf::dot(view.right,wind));
}

} // namespace relay::scene_detail
