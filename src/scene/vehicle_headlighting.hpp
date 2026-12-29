#pragma once

#include "vehicle.hpp"
#include "view_bounds.hpp"

#include <span>

namespace relay::scene_detail {

// Reduce the downhill slope by the inverse of the desired pavement range.
// The LowBeam optic applies the same stretch to its angular cutoff.
inline constexpr float playerBeamThrow=1.25f;
inline constexpr float playerBeamDip=.011f/playerBeamThrow;
// Aim from the actual lamp sockets. Give close-set lamps a little more
// toe-out. The widely overlapping spill still lights the lane centre.
inline float projectorYaw(float socketX,float intact) {
    const float narrow=rf::clamp((.78f-std::abs(socketX))/.48f);
    return std::copysign(.019f+.014f*narrow+.065f*(1.f-intact),socketX);
}
inline constexpr float trafficLowBeamReach=118.f;
inline constexpr float trafficHeadlampActivation=158.f;
// Preserve the daylight running ring. At night the projector must still
// read through the cover once its distant, unresolved sprite has faded.
inline constexpr float trafficHeadlampGain(float night) { return .48f+.64f*night; }
inline constexpr float playerRunningGain(float night) { return 1.f+10.2f*night; }
inline constexpr float trafficRunningGain(float night) { return 1.f+6.6f*night; }

struct LowBeamSupport {
    V3 normal{};
    float weight{};
};

inline LowBeamSupport lowBeamSupport(std::span<const Wheel> wheels) {
    if (wheels.size()!=4u) return {};
    V3 normal{};
    float axleWeight[2]{};
    for (unsigned index=0;index<wheels.size();++index) {
        const auto& wheel=wheels[index];
        // Blend through lost contact and disregard steep kerb faces.
        const float support=wheel.contactBlend*rf::clamp((wheel.normal.y-.55f)/.32f);
        axleWeight[index/2u]+=support;
        normal+=wheel.normal*support;
    }
    return {rf::normalized(normal),.94f*rf::clamp(std::min(axleWeight[0],axleWeight[1]))};
}

inline V3 lowBeamDirection(const Mat4& pose,V3 aim,LowBeamSupport support={}) {
    const auto bodyForward=rf::normalized(rf::transformVector(pose,{0.f,0.f,1.f}));
    const auto axis=rf::normalized(rf::transformVector(pose,aim));
    const auto horizontal=rf::normalized(V3{axis.x,0.f,axis.z});
    if (rf::dot(horizontal,horizontal)<.5f) return {0.f,-.012f,1.f};
    const float grade=-rf::dot(support.normal,horizontal)/std::max(.55f,support.normal.y);
    const float airborne=std::clamp(bodyForward.y*.65f,-.13f,.052f);
    const float base=std::clamp(rf::mix(airborne,grade,support.weight),-.16f,.12f);
    const float mount=std::clamp(axis.y-bodyForward.y,-.12f,.006f);
    return rf::normalized(horizontal+V3{0.f,base+mount,0.f});
}

inline bool seesTrafficBeam(const ViewBounds& view,V3 center,const Mat4& pose,float distance) {
    if (distance>=trafficHeadlampActivation) return false;
    const V3 along=rf::transformVector(pose,{0.f,0.f,.5f*trafficLowBeamReach});
    const V3 across=rf::transformVector(pose,{29.f,0.f,0.f});
    const V3 extent{std::abs(along.x)+std::abs(across.x)+2.f,
        std::abs(along.y)+std::abs(across.y)+7.f,std::abs(along.z)+std::abs(across.z)+2.f};
    return view.sees(center+along-V3{0.f,.65f,0.f},extent,trafficHeadlampActivation);
}

} // namespace relay::scene_detail
