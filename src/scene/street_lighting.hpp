#pragma once

#include "view_bounds.hpp"
#include "draw_helpers.hpp"
#include "world_weather.hpp"
#include "runtime_budget.hpp"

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

// Keep the horizontal cutoff even for a lamp on a tall flyover. The
// illumination bounds enclose the 1 m diffuser box as well as the cone.
template<class Visit>
void queryLampCones(const SceneVisibility& tree,const ViewBounds& view,float reach,Visit visit) {
    tree.queryClipped(view.frustum,[&](const rf::VisibilityBounds& bounds) {
        return lightBoundsDistanceSquared(view.origin,bounds)<reach*reach;
    },[&](unsigned id,const rf::VisibilityBounds&,int planes) { visit(id,planes); });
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
struct LampPools { float road,track,tunnel; };

inline LampPools lampPools(unsigned tier,const RuntimeBudget& budget) {
    // A Performance machine can use lighting tier 2. Custom can use the same
    // tier, so select the cheaper policy by preset rather than by tier alone.
    if (!budget.active())
        return {streetPoolReach(tier),streetPoolReach(tier,true),streetPoolReach(tier)};
    const bool fast=!budget.minimal() && tier>=2u;
    const auto normal=budget.minimal()?LampPools{114,192,126}:
                      fast?LampPools{260,390,290}:LampPools{176,290,200};
    const auto busy=budget.minimal()?LampPools{98,152,108}:
                    fast?LampPools{188,300,204}:LampPools{138,215,154};
    const auto scale=[&](float a,float b,float limit) {
        return std::min(limit,a+(b-a)*budget.pressure());
    };
    return {scale(normal.road,busy.road,streetPoolReach(tier)),
            scale(normal.track,busy.track,streetPoolReach(tier,true)),
            scale(normal.tunnel,busy.tunnel,streetPoolReach(tier))};
}
inline float lampPoolFade(float distance,float reach) {
    // Keep at least 80 m fully lit even under sustained load on Minimal.
    return reach==streetPoolRange?streetPoolVisibility(distance):
        1.f-smooth(std::max(80.f,reach*.70f),reach,distance);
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
// Direct surface lighting only. Markers, signs and visible lamp faces
// keep their normal optical range independently of these caps.
struct FixtureBudget {
    unsigned paths,doors,airportSpots,exterior,signals,accents;
    float reach,houseReach,airportReach;
    bool ridge;
};
inline FixtureBudget fixtureBudgetFor(unsigned tier,const RuntimeBudget& budget) {
    if (budget.minimal()) return {0,1,1,1,0,0,54.f,84.f,72.f,false};
    if (budget.performance()) {
        if (tier>=2u) return {2,3,3,3,1,0,108.f,185.f,140.f,false};
        return {1,2,2,2,0,0,80.f,132.f,106.f,false};
    }
    return {std::array{1u,2u,5u,7u}[tier],std::array{3u,5u,8u,12u}[tier],
            std::array{2u,4u,8u,12u}[tier],std::array{1u,3u,7u,11u}[tier],
            std::array{0u,0u,4u,8u}[tier],std::array{0u,0u,2u,4u}[tier],
            entranceRange(tier),housePoolRange(tier),std::array{105.f,165.f,230.f,320.f}[tier],tier>=2u};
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
    void emit(const gfx::Light& source,float power,float scale=1.f,
              int planes=rf::CullingFrustum::allPlanes) const;
    static void filter(gfx::Light& light,float distance,float range,bool economy);
};

// Evaluate the whole cone so a strip just above the windscreen still
// illuminates the road. A descending approach can see below eye level.
template<class Submit>
void drawTunnelLights(const WorldArt& world,const FixtureOptics& optics,unsigned tier,bool showOptics,Submit submit,
                      const RuntimeBudget& budget={}) {
    const auto& view=optics.view;
    const float pool=lampPools(tier,budget).tunnel;
    // Keep tiny sign projectors readable. Ceiling strips have a separate
    // pool range and retain the original diffuse emitters above the road.
    const float signs=streetPoolReach(tier);
    queryLampCones(world.tunnelLightVisibility,view,showOptics?optics.reach:signs,[&](unsigned index,int planes) {
        const auto& source=world.tunnelLights[index];
        // Keep the depth-tested diffuser glow independent of pool range
        // and of the dusk sensor. Shielded sign lights have no visible bulb.
        const bool strip=source.direction.y<-.9f;
        if (showOptics && strip) optics.emit(source,1.f,.72f,planes);
        const float reach=strip?pool:signs;
        const float squared=lightDistanceSquared(view.origin,source.position);
        if (squared>=reach*reach) return;
        const float d=std::sqrt(squared);
        const float weight=lampPoolFade(d,reach);
        if (weight<=0.f) return;
        auto light=source;
        light.intensity*=weight;
        light.castShadow=false;
        light.contactShadowReach=0.f;
        light.stableDirectLighting=true;
        const bool simple=strip && budget.active();
        FixtureOptics::filter(light,d,simple?std::min(reach,budget.minimal()?72.f:108.f):reach,false);
        if (simple) light.fogScattering=light.lensFlare=0.f;
        submit(light);
    });
}

struct StreetShadows {
    std::array<std::pair<rf::V3,float>,2> volumes{};
    unsigned count{};
};

StreetShadows drawStreetLights(gfx::Renderer&,const WorldArt&,const ViewBounds&,const Race*,
    unsigned quality,float power,bool castShadows,const WeatherFrame&,std::vector<gfx::ParticleSprite>& glows,
    const RuntimeBudget& budget={});
}
