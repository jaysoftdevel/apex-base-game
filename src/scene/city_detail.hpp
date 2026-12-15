#pragma once

#include "geometry.hpp"

#include <frontier/culling.hpp>

#include <algorithm>
#include <array>

namespace relay::scene_detail {

inline constexpr float cityTextureReach=1500.f;
inline constexpr float buildingTextureReach=3000.f;
inline constexpr std::array cityTextureBands{235.f,680.f,cityTextureReach,buildingTextureReach};

inline float buildingStreetDistanceSquared(V3 eye,const rf::VisibilityBounds& bounds) {
    // A driver close to a tower needs its continuous facade treatment from the base to the roof.
    eye.y=bounds.center.y;
    return bounds.distanceSquared(eye);
}

inline constexpr int buildingTextureEdge(float metres,int fullEdge) {
    const int edge=metres<106.f?fullEdge:metres<205.f?2048:metres<365.f?1024:
        metres<690.f?512:metres<cityTextureReach?256:128;
    return std::min(fullEdge,edge);
}

} // namespace relay::scene_detail
