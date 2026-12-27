#pragma once

#include <algorithm>
#include <frontier/culling.hpp>

namespace relay::scene_detail {

// Only for asynchronous requests. No speed-dependent term belongs in the
// projection used to create the camera draw list.
struct StreamWindow {
    static constexpr unsigned capacity=40;
    float scale,reach,reveal;
    unsigned slots;
};
inline constexpr StreamWindow streamWindow(float speed,bool turning,bool busy,bool priming) {
    if (priming) return {1.f,0.f,0.f,0};
    const float fast=std::clamp((speed-16.f)/48.f,0.f,1.f);
    const float turn=turning?1.f:0.f;
    const float range=std::clamp(128.f+speed*3.4f,128.f,360.f);
    const unsigned slots=24u+unsigned(12.f*fast)+unsigned(4.f*turn);
    return {rf::cameraGuardScale+.15f*fast+.13f*turn,
            busy?std::min(range,170.f):range,
            busy?0.f:95.f*fast+28.f*turn,busy?8u:slots};
}

} // namespace relay::scene_detail
