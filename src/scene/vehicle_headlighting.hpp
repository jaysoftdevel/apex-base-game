#pragma once

#include "view_bounds.hpp"

namespace relay::scene_detail {

inline constexpr float trafficLowBeamReach=118.f;
inline constexpr float trafficHeadlampActivation=158.f;
inline constexpr float trafficHeadlampGain=.48f;

inline bool seesTrafficBeam(const ViewBounds& view,V3 center,const Mat4& pose,float distance) {
    if (distance>=trafficHeadlampActivation) return false;
    const V3 along=rf::transformVector(pose,{0.f,0.f,.5f*trafficLowBeamReach});
    const V3 across=rf::transformVector(pose,{29.f,0.f,0.f});
    const V3 extent{std::abs(along.x)+std::abs(across.x)+2.f,
        std::abs(along.y)+std::abs(across.y)+7.f,std::abs(along.z)+std::abs(across.z)+2.f};
    return view.sees(center+along-V3{0.f,.65f,0.f},extent,trafficHeadlampActivation);
}

} // namespace relay::scene_detail
