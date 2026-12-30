#pragma once

#include "view_bounds.hpp"
#include "draw_helpers.hpp"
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

inline constexpr float streetPoolReach(unsigned tier,bool track=false) {
    return track?std::array{305.f,445.f,760.f,streetPoolRange}[tier]:
        std::array{142.f,245.f,520.f,streetPoolRange}[tier];
}
inline float streetPoolFade(unsigned tier,float distance,bool track=false) {
    const float reach=streetPoolReach(tier,track);
    return tier==3u?streetPoolVisibility(distance):1.f-smooth(reach*.70f,reach,distance);
}

// The emitter survives long after the footprint has fallen below the
// local light budget. All exterior lamps share the same distance filter.
inline constexpr float opticRange(unsigned tier) {
    return std::array{740.f,1150.f,streetLampVisibility,streetLampVisibility}[tier];
}
inline float opticVisibility(float distance,float range) {
    return 1.f-smooth(std::min(1662.f,range*.82f),range,distance);
}
inline float fixtureFilter(float distance,float reach) {
    return smooth(.24f*reach,.86f*reach,distance);
}
inline constexpr float entranceRange(unsigned tier) {
    return std::array{96.f,136.f,184.f,240.f}[tier];
}
// Only the diffuser is visible at long range. Direct illumination of
// the door and porch takes a slot from the existing local-light budget.
inline constexpr float housePoolRange(unsigned tier) {
    return std::array{220.f,310.f,415.f,540.f}[tier];
}
inline constexpr float houseOpticRange(unsigned tier) {
    return opticRange(tier)*1.45f;
}
inline float houseApproach(float distance,float reach) {
    return 1.f-smooth(reach*.17f,reach,distance);
}
inline float airExtinction(const WeatherFrame& weather) {
    return .00036f+.0030f*smooth(.16f,.92f,weather.fog)+.00125f*weather.rain;
}

// A single, depth-tested optical source per physical fixture. Only the
// closest spots below this layer need a full clustered lighting entry.
struct FixtureOptics {
    const ViewBounds& view;
    std::vector<gfx::ParticleSprite>& sprites;
    float reach,extinction;

    bool visible(const rf::VisibilityBounds& bounds) const {
        return bounds.distanceSquared(view.origin)<reach*reach && view.frustum.intersects(bounds);
    }
    void emit(const gfx::Light& source,float power,float scale=1.f) const;
    static void filter(gfx::Light& light,float distance,float range,bool economy);
};

// Evaluate the whole cone so a strip just above the windscreen still
// illuminates the road. A descending approach can see below eye level.
template<class Submit>
void drawTunnelLights(const WorldArt& world,const FixtureOptics& optics,unsigned tier,bool showOptics,Submit submit) {
    const auto& view=optics.view;
    const auto visible=[&](const rf::VisibilityBounds& bounds) {
        const float reach=showOptics?optics.reach:streetPoolReach(tier);
        return lightBoundsDistanceSquared(view.origin,bounds)<reach*reach && view.frustum.intersects(bounds);
    };
    world.tunnelLightVisibility.query(visible,[&](unsigned index,const rf::VisibilityBounds& bounds) {
        if (!visible(bounds)) return;
        const auto& source=world.tunnelLights[index];
        // Keep the depth-tested diffuser glow independent of pool range
        // and of the dusk sensor. Shielded sign lights have no visible bulb.
        if (showOptics && source.direction.y<-.9f) optics.emit(source,1.f,.72f);
        const float d=std::sqrt(lightDistanceSquared(view.origin,source.position));
        const float weight=streetPoolFade(tier,d);
        if (weight<=0.f) return;
        auto light=source;
        light.intensity*=weight;
        light.castShadow=false;
        light.contactShadowReach=0.f;
        light.stableDirectLighting=true;
        FixtureOptics::filter(light,d,streetPoolReach(tier),false);
        submit(light);
    });
}

struct StreetShadows {
    std::array<std::pair<rf::V3,float>,2> volumes{};
    unsigned count{};
};

StreetShadows drawStreetLights(gfx::Renderer&,const WorldArt&,const ViewBounds&,const Race*,
    unsigned quality,float power,bool castShadows,const WeatherFrame&,std::vector<gfx::ParticleSprite>& glows);
}
