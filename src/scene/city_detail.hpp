#pragma once

#include "geometry.hpp"
#include "world_art.hpp"

#include <frontier/culling.hpp>

#include <algorithm>
#include <array>

namespace relay::scene_detail {

inline constexpr float cityTextureReach=3000.f;
inline constexpr float buildingTextureReach=6000.f;
inline constexpr std::array cityTextureBands{470.f,1360.f,cityTextureReach,buildingTextureReach};

inline float buildingStreetDistanceSquared(V3 eye,const rf::VisibilityBounds& bounds) {
    // A driver close to a tower needs its continuous facade treatment from the base to the roof.
    eye.y=bounds.center.y;
    return bounds.distanceSquared(eye);
}

inline constexpr int buildingTextureEdge(float metres,int fullEdge) {
    const int edge=metres<106.f?fullEdge:metres<205.f?2048:metres<365.f?1024:
        metres<690.f?512:metres<1500.f?256:128;
    return std::min(fullEdge,edge);
}

inline constexpr int windowTextureEdge(float metres,int edge) {
    const int limit=metres<150.f?edge:metres<340.f?512:metres<730.f?256:128;
    return std::min(edge,limit);
}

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
