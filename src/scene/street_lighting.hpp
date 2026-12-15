#pragma once

#include "view_bounds.hpp"

#include <frontier/culling.hpp>
#include <frontier/detail/light_bounds.hpp>
#include <frontier/renderer.hpp>

namespace relay { class Race; }

namespace relay::scene_detail {

inline float lightDistanceSquared(rf::V3 a,rf::V3 b) {
    const auto delta=a-b;
    return delta.x*delta.x+delta.z*delta.z;
}

inline float lightBoundsDistanceSquared(rf::V3 eye,const rf::VisibilityBounds& bounds) {
    const auto delta=eye-bounds.center;
    const float x=std::max(0.f,std::abs(delta.x)-bounds.halfExtent.x);
    const float z=std::max(0.f,std::abs(delta.z)-bounds.halfExtent.z);
    return x*x+z*z;
}

inline rf::VisibilityBounds streetLampBounds(const rf::gfx::Light& light) {
    const auto [center,radius]=rf::gfx::detail::spotInfluence(light.position,light.direction,light.radius,light.outerCone);
    const rf::V3 lo{std::min(center.x-radius,light.position.x-1.f),
        std::min(center.y-radius,light.position.y-1.f),std::min(center.z-radius,light.position.z-1.f)};
    const rf::V3 hi{std::max(center.x+radius,light.position.x+1.f),
        std::max(center.y+radius,light.position.y+1.f),std::max(center.z+radius,light.position.z+1.f)};
    return {(lo+hi)*.5f,(hi-lo)*.5f};
}

inline constexpr float motorwayLightActivation=1000.f;
inline constexpr float motorwayDetailLimit=312.f;

inline rf::VisibilityBounds motorwayLampBounds(const MotorwayLamp& lamp) {
    const auto distant=streetLampBounds(lamp.distant);
    auto lo=distant.center-distant.halfExtent;
    auto hi=distant.center+distant.halfExtent;
    for (const auto& beam:lamp.beams) {
        const auto bounds=streetLampBounds(beam);
        const auto low=bounds.center-bounds.halfExtent;
        const auto high=bounds.center+bounds.halfExtent;
        lo={std::min(lo.x,low.x),std::min(lo.y,low.y),std::min(lo.z,low.z)};
        hi={std::max(hi.x,high.x),std::max(hi.y,high.y),std::max(hi.z,high.z)};
    }
    return {(lo+hi)*.5f,(hi-lo)*.5f};
}

void drawMotorwayLights(gfx::Renderer&,const WorldArt&,const ViewBounds&,const Race*,unsigned quality,float power);
}
