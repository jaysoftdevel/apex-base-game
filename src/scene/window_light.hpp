#pragma once

namespace relay::scene_detail {

constexpr float windowLightFalloff(float distanceSquared) {
    // Surface radiance is independent of range. Projected coverage and the
    // atmosphere already attenuate distant rooms. Roll off only the last
    // part of the sightline to keep small lights from sparkling at the clip.
    constexpr float halfBrightnessDistance=4200.f;
    return 1.f/(1.f+distanceSquared/(halfBrightnessDistance*halfBrightnessDistance));
}

} // namespace relay::scene_detail
