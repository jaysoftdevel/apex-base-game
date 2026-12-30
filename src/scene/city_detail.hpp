#pragma once

#include "route_corridor.hpp"

#include "geometry.hpp"
#include "world_art.hpp"

#include <frontier/culling.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace relay::scene_detail {

// Limit the angular step when travel changes direction. Resolve the 180
// degree tie consistently so a little tyre slip cannot flip the orbit.
inline float advanceChaseYaw(float from,float target,float seconds) {
    constexpr float circle=2.f*rf::pi;
    const auto dt=std::clamp(seconds,0.f,.1f);
    const auto delta=std::remainder(target-from,circle);
    const float sweep=std::abs(delta)>rf::pi-.016f?std::abs(delta):delta;
    const float cap=4.8f*dt;
    return std::remainder(from+std::clamp(sweep*rf::dampingWeight(7.5f,dt),-cap,cap),circle);
}

// Keep a short, decaying prediction while the driver brakes into a bend.
// A route edit, teleport or change of direction invalidates it immediately.
struct RouteMomentum {
    float speed{}, hold{};
    float update(float measured,float dt,bool continuous) {
        const float step=std::clamp(dt,0.f,.1f);
        if (!continuous) { speed=0.f; hold=0.f; }
        if (measured>=2.f) hold=.9f;
        else hold=std::max(0.f,hold-step);
        speed=hold>0.f?std::max(measured,std::max(2.f,speed-24.f*step)):0.f;
        return speed;
    }
};

// Only carry meshes which were already on the GPU before a stop or heading
// change. This cache cannot queue uploads or displace the new route forecast.
struct CornerRetention {
    std::array<unsigned,20> batches{};
    unsigned count{};
    float remaining{};
    V3 origin{};
    void advance(V3 car,float dt) {
        remaining=std::max(0.f,remaining-std::clamp(dt,0.f,.1f));
        if (rf::flatDistance(origin,car)>38.f || remaining<=0.f) { count=0; remaining=0.f; }
    }
    void begin(V3 car) { origin=car; remaining=1.35f; count=0; }
    void keep(unsigned batch) {
        if (count<batches.size() && remaining>0.f) batches[count++]=batch;
    }
};

// Building tiles may use their complete shell while high detail is queued.
// A missing unpaired structure is never a successful loading slice.
struct ViewWarmup {
    unsigned stalled{}, peak=1u;
    float progress{};
    enum class State { Working, Ready, Stalled };
    State step(unsigned missing,unsigned pending,bool meshUpload,bool textureUpload,unsigned preparing) {
        const auto waiting=missing+pending;
        peak=std::max(peak,waiting);
        if (!waiting && !meshUpload) return State::Ready;
        progress=std::max(progress,std::min(.99f,1.f-float(waiting)/float(peak)));
        if (meshUpload || textureUpload) stalled=0u;
        else if (++stalled>=(pending && preparing ? 48u : 6u)) return State::Stalled;
        return State::Working;
    }
};

inline constexpr float cityTextureReach=1450.f;
inline constexpr float buildingTextureReach=2200.f;
inline constexpr std::array cityTextureBands{200.f,530.f,cityTextureReach,buildingTextureReach};

inline float buildingStreetDistanceSquared(V3 eye,const rf::VisibilityBounds& bounds) {
    // A driver close to a tower needs its continuous facade treatment from the base to the roof.
    eye.y=bounds.center.y;
    return bounds.distanceSquared(eye);
}

inline float textureDetailScale(float verticalFov,int renderHeight) {
    constexpr float referenceTangent=.70020754f; // tan(70 degrees / 2)
    const float relativePixels=(float(renderHeight)/1080.f)*referenceTangent/
        std::tan(std::clamp(verticalFov,1.f,175.f)*rf::pi/360.f);
    return std::clamp(std::sqrt(relativePixels),.66f,1.42f);
}

inline constexpr int buildingTextureEdge(float metres,int fullEdge,float screenScale) {
    const float distance=metres/screenScale;
    const int edge=distance<26.f?fullEdge:distance<64.f?2048:distance<140.f?1024:
        distance<300.f?512:distance<650.f?256:128;
    return std::min(fullEdge,edge);
}

// Do not prepare invisible detail for the defocused skyline. Predictive
// distances still promote a wall before the vehicle reaches the boundary.
inline constexpr int drivingFacadeEdge(float metres,int fullEdge,float screenScale,bool farLens) {
    const int edge=buildingTextureEdge(metres,fullEdge,screenScale);
    if (!farLens) return edge;
    return std::min(edge,metres>520.f?128:metres>330.f?256:edge);
}

inline constexpr int windowTextureEdge(float metres,int edge,float screenScale) {
    const float distance=metres/screenScale;
    const int limit=distance<56.f?edge:distance<112.f?1024:distance<158.f?512:distance<270.f?256:128;
    return std::min(edge,limit);
}

inline constexpr int facadeSurfaceEdge(float metres,int colorEdge,float screenScale) {
    return metres>72.f*screenScale?std::min(colorEdge,std::max(128,colorEdge/2)):colorEdge;
}

static_assert(buildingTextureEdge(20.f,4096,1.f)==4096 && buildingTextureEdge(190.f,4096,1.f)==512);
static_assert(buildingTextureEdge(1000.f,4096,1.42f)==128 && windowTextureEdge(340.f,1024,1.f)==128);

// A wide forecast corridor is useful for missing geometry but is a poor
// estimate of texture footprint. A tower 130 m beside the car is still
// 130 m away when we draw level with it. Measure the closest approach to
// a tile separately for each horizon and leave room for a camera orbit.
inline float routeTextureDistance(std::span<const ForecastSegment> path,const rf::VisibilityBounds& tile,
                           float current,float horizon,float margin) {
    float closest=current;
    for (const auto& segment:path) {
        const float reach=std::min(segment.length,horizon-segment.start);
        if (reach<=0.f || closest<=margin) break;
        const auto d=segment.direction;
        const auto offset=tile.center-segment.origin-d*(reach*.5f);
        const float x=std::abs(d.x),z=std::abs(d.z);
        const auto half=tile.halfExtent;
        // Project both footprints onto X, Z, the segment and its normal.
        // The largest separating gap underestimates corner distances, so
        // bends can request a finer level early but never a coarser one.
        const float gap=std::max({std::abs(offset.x)-half.x-x*reach*.5f,
            std::abs(offset.z)-half.z-z*reach*.5f,
            std::abs(offset.x*d.x+offset.z*d.z)-half.x*x-half.z*z-reach*.5f,
            std::abs(offset.x*d.z-offset.z*d.x)-half.x*z-half.z*x});
        closest=std::min(closest,gap);
    }
    return std::max(0.f,closest-margin);
}

// A legal turn can take us off the current spline. Keep these alternate
// sight lines at preview resolution until the driver actually commits.
// The branch lead includes the junction cost and ignores roads on other decks.
inline float approachTextureDistance(std::span<const ForecastSegment> path,
        const rf::VisibilityBounds& tile,float current,float horizon,float margin,
        float branchArrival,float scale) {
    const float primary=routeTextureDistance(path,tile,current,horizon,margin);
    const float alternate=std::max(150.f*scale,branchArrival-horizon);
    return std::min(primary,alternate);
}

inline constexpr int skylineTextureEdge(float metres,int fullEdge,float scale,bool rich) {
    const float d=metres/scale;
    return std::min(fullEdge,rich && d<545.f?512:d<1040.f?256:128);
}

// A 256px room covers a single opening, not an entire wall. Use the same
// size for colour and light to keep silhouettes aligned through mip changes.
inline constexpr int interiorTextureEdge(float metres,int fullEdge,float scale) {
    const float d=metres/scale;
    return std::min(fullEdge,d<82.f?256:d<145.f?128:64);
}

static_assert(windowTextureEdge(52.f,2048,1.f)==2048 && windowTextureEdge(98.f,2048,1.f)==1024);
static_assert(interiorTextureEdge(71.f,4096,1.f)==256 && facadeSurfaceEdge(65.f,1024,1.f)==1024);
static_assert(drivingFacadeEdge(551.f,4096,1.42f,true)==128 && drivingFacadeEdge(551.f,4096,1.42f,false)==256);

inline constexpr unsigned scanVisits(unsigned budget,float speed,float dt) {
    const float extra=std::clamp(dt*30.f-1.f,0.f,1.f)*std::clamp(speed/50.f,0.f,1.f);
    return budget+unsigned(float(budget)*extra+.5f);
}
static_assert(scanVisits(96,100.f,1.f/15.f)==192 && scanVisits(96,100.f,1.f/30.f)==96 &&
              scanVisits(96,0.f,.1f)==96 && scanVisits(96,100.f,.1f)==192);

enum class ScanChange { Continue, Reorient, Restart };
inline ScanChange textureScanChange(bool differentWorld,V3 delta,float facing) {
    if (differentWorld || rf::dot(delta,delta)>320.f*320.f) return ScanChange::Restart;
    if (facing<.34f) return ScanChange::Reorient;
    return ScanChange::Continue;
}

inline constexpr float architectureDetailRange(unsigned geometry) {
    return std::array{64.f,98.f,145.f,145.f}[std::min(geometry,3u)];
}

inline constexpr std::array richBuildingRanges{110.f,175.f,288.f,388.f};
inline constexpr float buildingExitScale=1.13f;
inline constexpr float cityNearRange=640.f;
inline constexpr float fineLayerExitScale=1.09f;

// A tower still fills a sizeable part of the screen at the ordinary
// handoff distance. Move its switch out by up to 20%, without expanding
// every low-rise tile or changing the camera's drawing distance.
inline constexpr float buildingDetailReach(float base,float halfHeight) {
    return base+std::min(base*.20f,std::max(0.f,halfHeight-12.f)*1.5f);
}

// Only preparation gets expanded bounds. A road crest can pitch the
// camera above a building, even with a wide horizontal texture guard.
inline rf::VisibilityBounds buildingGuardBounds(rf::VisibilityBounds bounds,float speed) {
    const float sweep=std::clamp(speed*.30f,0.f,30.f);
    bounds.halfExtent+=V3{sweep,16.f+sweep,sweep};
    return bounds;
}

// A momentary loss of the frustum or a quick reversal must not cancel a
// nearly complete group. Expire the hold on leaving the hysteresis band.
inline bool wantsBuildingDetail(BuildingLod& tile,float distanceSquared,float reach,bool ahead,
                                float turnHold,float dt) {
    const float exit=reach*buildingExitScale;
    if (distanceSquared>=exit*exit) {
        tile.detailHoldSeconds=0.f;
        return false;
    }
    const bool retained=tile.detailed || tile.detailHoldSeconds>0.f;
    if ((ahead || distanceSquared<95.f*95.f) && (retained || distanceSquared<reach*reach)) {
        tile.detailHoldSeconds=.65f;
        return true;
    }
    tile.detailHoldSeconds=std::max(tile.detailed?turnHold:0.f,tile.detailHoldSeconds-dt);
    return tile.detailHoldSeconds>0.f;
}

// Request every part, including parts already resident so the renderer
// keeps them through submission. Publish the choice only after the group
// has been checked. Draws and occluders must choose the same silhouette.
template<class Request>
inline void resolveBuildingDetail(BuildingLod& tile,bool wanted,Request&& request) {
    bool ready=wanted;
    if (wanted) for (auto mesh:tile.streamedMeshes)
        if (!request(mesh)) ready=false;
    tile.detailed=ready;
}

// Keep the full mesh group pinned for the last frames of a rapid retreat.
// Bound that extra hold so a teleport cannot request the previous district.
inline constexpr float facadeReleaseMargin=30.f;
// During initial residency no road prediction is consumed. Bound this
// repeated pass by the largest possible detailed tower and its release band.
inline constexpr float buildingPreparationReach(float normal,float detailDistance,bool preload) {
    return preload?std::min(normal,detailDistance*1.20f*buildingExitScale+facadeReleaseMargin):normal;
}

inline bool retainFacade(const BuildingLod& tile,float metres,float reach) {
    return tile.detailBlend>0.f && metres<reach*buildingExitScale+facadeReleaseMargin;
}

inline float facadeCoverage(float metres,float reach,float width) {
    const float t=std::clamp((reach-metres)/width,0.f,1.f);
    return t*t*(3.f-2.f*t);
}

// Keep one opaque depth owner. The resident skyline covers that owner
// until wall colour arrives. Slow the first part of the reveal for a cold
// atlas, without making residency of optional maps a blocking condition.
inline float facadeHandoff(float previous,float metres,float reach,float dt,bool preload,
                           bool colorReady=true) {
    const float target=facadeCoverage(metres,reach,std::max(30.f,.28f*reach));
    if (preload) return target;
    const float rate=!colorReady && target>previous && previous<.32f?.78f:2.4f;
    const float step=std::clamp(dt,0.f,.05f)*rate;
    return std::clamp(target,previous-step,previous+step);
}

// Only attached trim with a solid wall behind it may enter the blend pass.
// Some roads and vegetation also use the architecture detail layer.
inline bool facadeTrim(const StaticBatch& part) {
    return part.buildingLod!=~0u && !part.coarse.value && !part.material.virtualTexture.value &&
        (part.layer==SceneryLayer::ArchitectureDetail || part.layer==SceneryLayer::CloseDetail ||
         (part.layer==SceneryLayer::Buildings && part.detailRange>0.f)) &&
        (part.material.alphaMode==gfx::AlphaMode::Opaque || part.material.alphaMode==gfx::AlphaMode::Blend);
}

inline float trimHandoff(float& reveal,float metres,float reach,float dt,bool preload) {
    // The distance term also applies on the way out. An asynchronous trim
    // mesh that first arrives inside the band gets its own short reveal.
    reveal=preload?1.f:std::min(1.f,reveal+std::clamp(dt,0.f,.05f)*3.2f);
    return facadeCoverage(metres,reach,std::max(14.f,.31f*reach))*reveal*reveal*(3.f-2.f*reveal);
}

// A pane has a reflective contribution even where its tint is almost clear.
// Ramp the coating and dielectric interface with the trim as well.
inline void fadeFacadeTrim(gfx::Material& material,float opacity) {
    material.alphaMode=gfx::AlphaMode::Blend;
    material.albedo.a*=opacity;
    material.grazingOpacity*=opacity;
    if (material.glassIOR>=1.f) {
        material.glassIOR=rf::mix(1.f,material.glassIOR,opacity);
        material.glassReflectance*=opacity;
        material.glassThickness*=opacity;
    }
    material.castShadow=material.castLocalShadow=false;
    material.temporalReactive=true;
}

inline constexpr int facadePreviewEdge(int requested,bool pressure) {
    return std::min(requested,pressure?128:256);
}

inline bool selectedBuildingLayer(const BuildingLod* tile,bool skyline) {
    return !tile || tile->detailed!=skyline;
}

// At the switch, a 15 cm lamp column spans about 0.15 pixels. Use the
// output resolution so dynamic render-scale changes cannot toggle props.
// Navigation signs, lamp sprites and light sources use independent paths.
inline float streetFurnitureRange(float verticalFov,int outputHeight) {
    const float focalPixels=.5f*float(outputHeight)/std::tan(std::clamp(verticalFov,1.f,175.f)*rf::pi/360.f);
    return std::max(cityNearRange,focalPixels);
}

// Traffic signal housings, sign poles and ordinary paint become subpixel
// before the road or buildings do. Keep motorway panels and their separate
// support batches together, even when the support is a breakable prop.
inline bool smallStreetPart(const WorldArt& world,const StaticBatch& batch) {
    if (batch.highwayPanel || batch.motorwayPaint || batch.ledDisplay ||
        batch.layer!=SceneryLayer::Main) return false;
    if (batch.roadsideSign!=~0u) return !world.roadsideSigns[batch.roadsideSign].supportsHighwayPanel;
    return batch.roadMarking;
}

// This broad phase can reject only batches whose ordinary camera test
// must fail outside the near range. Shadow and reflection passes bypass it.
inline bool distantCityBatch(const WorldArt& world,const StaticBatch& batch) {
    if (batch.detailRange>0.f && batch.detailRange*fineLayerExitScale<=cityNearRange) return false;
    if (batch.layer==SceneryLayer::ArchitectureDetail || batch.layer==SceneryLayer::CloseDetail) return false;
    if (smallStreetPart(world,batch)) return false;
    if (batch.roadsideSign!=~0u &&
        world.roadsideSigns[batch.roadsideSign].lod!=RoadsideLod::None) return false;
    if (batch.buildingLod!=~0u && batch.layer!=SceneryLayer::Skyline) {
        const auto& tile=world.buildingLods[batch.buildingLod];
        // Expanded tile bounds must fit inside the near neighborhood of
        // this batch, including any off-center roof or facade attachments.
        const V3 offset=tile.center-batch.center;
        const float x=std::max(0.f,std::abs(offset.x)+tile.halfExtent.x-batch.halfExtent.x);
        const float z=std::max(0.f,std::abs(offset.z)+tile.halfExtent.z-batch.halfExtent.z);
        const float margin=cityNearRange-facadeReleaseMargin-
            buildingDetailReach(richBuildingRanges.back(),tile.halfExtent.y)*buildingExitScale;
        static_assert(cityNearRange>richBuildingRanges.back()*1.20f*buildingExitScale+facadeReleaseMargin);
        if (x*x+z*z<margin*margin) return false;
    }
    return true;
}

inline constexpr float roadsideDetailRange(RoadsideLod lod,unsigned geometry) {
    constexpr std::array<std::array<float,4>,unsigned(RoadsideLod::Count)> reaches{{
        {},{88.f,118.f,166.f,215.f},{44.f,58.f,78.f,103.f},{31.f,44.f,61.f,84.f}
    }};
    return reaches[unsigned(lod)][std::min(geometry,3u)];
}

} // namespace relay::scene_detail
