#pragma once

#include "vehicle_fitment.hpp"
#include <algorithm>
#include <cmath>

namespace relay::hud_detail {

// Clockwise in screen space. At a full charge this sweeps from 10 past 12 to 4.
inline constexpr float nosStart=rf::pi*7.f/6.f;
inline float nosAngle(float charge) { return nosStart+rf::pi*rf::clamp(charge); }

inline Color damageInk(float harm) {
    if (harm<=0.f) return {1,1,1,1};
    const float t=rf::clamp(harm);
    return {1.f,rf::mix(.89f,.105f,t),rf::mix(.105f,.065f,t),1.f};
}

// One reusable set of antialiased white strokes for the current model. A
// scratched fender can change tint without uploading a single new texel.
struct VehicleDiagram {
    static constexpr int edge=512;
    struct Stroke {
        float x,y,w,h;
        rf::gfx::ImageRegion uv;
        CrashPart part;
        V3 sample;
        float reach;
        bool detachedOnly;
        float damage(const Damage&) const;
    };
    CarClass model=CarClass::Count;
    std::vector<Stroke> strokes;
    std::vector<unsigned char> trace(CarClass,const VehicleFitment&);
};

} // namespace relay::hud_detail
