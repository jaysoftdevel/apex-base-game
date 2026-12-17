#pragma once

#include "geometry.hpp"
#include "world_art.hpp"

#include <frontier/culling.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace relay::scene_detail {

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

inline constexpr int windowTextureEdge(float metres,int edge,float screenScale) {
    const float distance=metres/screenScale;
    const int limit=distance<36.f?edge:distance<118.f?512:distance<270.f?256:128;
    return std::min(edge,limit);
}

inline constexpr int facadeSurfaceEdge(float metres,int colorEdge,float screenScale) {
    return metres>40.f*screenScale?std::min(colorEdge,std::max(128,colorEdge/2)):colorEdge;
}

static_assert(buildingTextureEdge(20.f,4096,1.f)==4096 && buildingTextureEdge(190.f,4096,1.f)==512);
static_assert(buildingTextureEdge(1000.f,4096,1.42f)==128 && windowTextureEdge(340.f,1024,1.f)==128);

inline constexpr float architectureDetailRange(unsigned geometry) {
    return std::array{64.f,98.f,145.f,145.f}[std::min(geometry,3u)];
}

inline constexpr float roadsideDetailRange(RoadsideLod lod,unsigned geometry) {
    constexpr std::array<std::array<float,4>,unsigned(RoadsideLod::Count)> reaches{{
        {},{88.f,118.f,166.f,215.f},{44.f,58.f,78.f,103.f},{31.f,44.f,61.f,84.f}
    }};
    return reaches[unsigned(lod)][std::min(geometry,3u)];
}

} // namespace relay::scene_detail
