#pragma once

namespace relay::scene_detail {

constexpr float windowLightFalloff(float distanceSquared) {
    constexpr float halfBrightnessDistance=1000.f;
    return 1.f/(1.f+distanceSquared/(halfBrightnessDistance*halfBrightnessDistance));
}

} // namespace relay::scene_detail
