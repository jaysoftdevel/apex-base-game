#pragma once
#include <algorithm>
#include <cmath>

namespace relay::scene_detail {

// Use the damped road speed so the lens does not pulse on shifts or bumps.
// A 20% shutter setting is the Max default. Lower settings fade the zoom out.
inline float shutterTravel(float metresPerSecond,float strength,float inspection,bool driving) {
    if (!driving || strength<=0.f) return 0.f;
    const float t=std::clamp((metresPerSecond-26.f)/48.f,0.f,1.f);
    return t*t*(3.f-2.f*t)*std::min(1.f,strength*5.f)*(1.f-inspection);
}

// Change real focal length before constructing view, frustum and lens.
// Mounted cameras keep more of their peripheral view.
inline float travelFov(float degrees,float travel,bool mounted) {
    if (travel<=0.f) return degrees;
    constexpr float radians=3.14159265359f/360.f;
    const float zoom=1.f+travel*(mounted?.105f:.26f);
    return std::atan(std::tan(degrees*radians)/zoom)/radians;
}

} // namespace relay::scene_detail
