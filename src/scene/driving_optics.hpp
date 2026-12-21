#pragma once
#include <algorithm>
#include <cmath>

namespace relay::scene_detail {

// The vector shutter follows the motion blur setting. Lens magnification
// remains available to drivers who switch blur off.
inline float shutterTravel(float metresPerSecond,float strength,float inspection,bool driving) {
    if (!driving || strength<=0.f) return 0.f;
    const float t=std::clamp((metresPerSecond-26.f)/48.f,0.f,1.f);
    return t*t*(3.f-2.f*t)*std::min(1.f,strength*5.f)*(1.f-inspection);
}

// Keep urban speeds near the chosen FOV and continue tightening the lens
// above the shutter's 74 m/s ceiling, even on the fastest cars.
inline float roadZoom(float metresPerSecond) {
    const float speed=std::max(0.f,metresPerSecond-16.f);
    return speed*speed/(speed*speed+54.f*54.f);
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
