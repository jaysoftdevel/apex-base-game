#pragma once

#include <frontier/math.hpp>

namespace relay::hud_detail {

// North is +Z. Looking north, the camera and the driving HUD both use
// cross(forward, up) = -X for screen right. Screen Y grows downward.
// The same change of basis is its own inverse for pointer input.
struct WorldMapProjection {
    rf::V3 origin,center;
    float scale;

    static rf::V3 direction(rf::V3 delta) { return {-delta.x,0.f,-delta.z}; }
    rf::V3 operator()(rf::V3 world) const { return origin+direction(world-center)*scale; }
    rf::V3 locate(float x,float y) const { return center+direction({x-origin.x,0.f,y-origin.z})/scale; }

    void zoomAt(float x,float y,float nextScale) {
        center+=direction({x-origin.x,0.f,y-origin.z})*(1.f/scale-1.f/nextScale);
        scale=nextScale;
    }
    void drag(float dx,float dy) { center=center-direction({dx,0.f,dy})/scale; }
};

} // namespace relay::hud_detail
