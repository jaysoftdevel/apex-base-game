#pragma once
#include <algorithm>
#include <cmath>

namespace relay::scene_detail {

inline constexpr float gameDefocusScale=.70f;

// The vector shutter follows the motion blur setting. Lens magnification
// remains available to drivers who switch blur off.
inline float shutterTravel(float metresPerSecond,float strength,float inspection,bool driving) {
    if (!driving || strength<=0.f) return 0.f;
    const float t=std::clamp((metresPerSecond-16.f)/44.f,0.f,1.f);
    return t*t*(3.f-2.f*t)*std::min(1.f,strength*5.f)*(1.f-inspection);
}

// Keep the low-speed exposure unchanged. The high-speed shutter grows
// progressively, using the existing motion vectors and protected subject.
inline float drivingShutterGain(float travel,float radial) {
    // Build motion at normal motorway speeds without blowing out the
    // exposure at maximum speed. NOS adds a short optical tail as well.
    const float sweep=travel*(2.f-travel);
    return (1.f+3.25f*sweep)*(1.f+.14f*radial);
}

// The compatibility renderer uses the same protected radial resolve but has
// no motion vectors. Ease its response earlier, staying within [0,1].
inline float roadShutter(float travel,bool radialOnly) {
    const float sweep=travel*(2.f-travel);
    return radialOnly?sweep*(1.40f-.40f*sweep):.82f*sweep;
}

inline float boostShutter(float strength,float boost,float zoom,float onset) {
    const float amount=boost*(.43f+.47f*zoom)+.24f*onset;
    return std::clamp(strength*5.f,0.f,1.f)*std::min(amount,.96f);
}

// Keep urban speeds near the chosen FOV and continue tightening the lens
// above the shutter's 60 m/s ceiling, even on the fastest cars.
inline float roadZoom(float metresPerSecond) {
    const float speed=std::max(0.f,metresPerSecond-16.f);
    return speed*speed/(speed*speed+54.f*54.f);
}

// Minimal uses the camera lens alone. Keep the speed-only framing unchanged
// and give even a low-speed injection a visible, bounded tightening.
inline float minimalBoostFov(float cruising,bool mounted,float travel,float flow) {
    const float reduction=(.073f+.042f*std::clamp(travel,0.f,1.f))*(mounted?.52f:1.f);
    return cruising*(1.f-reduction*std::clamp(flow,0.f,1.f));
}

// Multiply focal lengths, not angles. A second gain from the open valve
// grows with road speed. Mounted views preserve more peripheral vision.
inline float travelFov(float degrees,float travel,bool mounted,float flow=0.f) {
    if (travel<=0.f && flow<=0.f) return degrees;
    constexpr float radians=3.14159265359f/360.f;
    const float gain=mounted?.060f:.130f;
    const float zoom=(1.f+gain*travel)*(1.f+gain*flow*(.43f+travel));
    return std::atan(std::tan(degrees*radians)/zoom)/radians;
}

} // namespace relay::scene_detail
