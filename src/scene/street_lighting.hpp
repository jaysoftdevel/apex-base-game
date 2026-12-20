#pragma once

#include "view_bounds.hpp"
#include "world_weather.hpp"

#include <frontier/culling.hpp>
#include <frontier/detail/light_bounds.hpp>
#include <frontier/renderer.hpp>

namespace relay { class Race; }

namespace relay::scene_detail {

inline constexpr float streetPoolScale=.63f,wetStreetTransmission=.88f;

void balanceStreetLampPools(WorldArt& world);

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
    const auto cone=light.type==gfx::LightType::Spot?
        gfx::detail::spotlightBounds(light.position,light.direction,light.radius,light.outerCone):
        rf::VisibilityBounds{light.position,{light.radius,light.radius,light.radius}};
    const auto low=cone.center-cone.halfExtent,high=cone.center+cone.halfExtent;
    const rf::V3 lo{std::min(low.x,light.position.x-1.f),std::min(low.y,light.position.y-1.f),
        std::min(low.z,light.position.z-1.f)};
    const rf::V3 hi{std::max(high.x,light.position.x+1.f),std::max(high.y,light.position.y+1.f),
        std::max(high.z,light.position.z+1.f)};
    return {(lo+hi)*.5f,(hi-lo)*.5f};
}

inline constexpr float streetPoolRange=1000.f;
inline constexpr float streetPoolVisibility(float distance) {
    const float t=std::clamp((distance-920.f)/(streetPoolRange-920.f),0.f,1.f);
    return 1.f-t*t*(3.f-2.f*t);
}

struct StreetShadows {
    std::array<std::pair<rf::V3,float>,2> volumes{};
    unsigned count{};
};

StreetShadows drawStreetLights(gfx::Renderer&,const WorldArt&,const ViewBounds&,const Race*,
    unsigned quality,float power,bool castShadows,const WeatherFrame&,std::vector<gfx::ParticleSprite>& glows);
}
