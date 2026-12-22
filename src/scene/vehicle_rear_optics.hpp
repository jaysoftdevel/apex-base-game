#pragma once

#include <algorithm>
#include <frontier/math.hpp>

namespace relay::scene_detail {

inline float rearRamp(float start,float end,float value) {
    const float t=std::clamp((value-start)/(end-start),0.f,1.f);
    return t*t*(3.f-2.f*t);
}

// Project the virtual image of the lamp through the eye onto the local
// road plane. The receiver shader still evaluates its own normal, water
// coverage and roughness. This point only bounds the light's influence.
struct RearMirror {
    rf::V3 point{};
    float range{};
};
inline RearMirror rearMirror(rf::V3 lens,rf::V3 eye,rf::V3 ground,rf::V3 normal) {
    const float h=rf::dot(lens-ground,normal),e=rf::dot(eye-ground,normal);
    if (h<=.003f || e<=.003f) return {lens,0.f};
    const auto image=lens-normal*(2.f*h);
    const auto hit=image+(eye-image)*(h/(h+e));
    return {hit,rf::length(hit-lens)};
}

inline float rearReflectionReach(float film) {
    return 1.5f*rf::mix(62.f,103.f,std::clamp(film,0.f,1.f));
}

inline float rearReflectionFade(float metres,float reach,float spareDistance) {
    // Fade over the whole added distance. Keep the spare bounded by the
    // horizon so a new car entering the queue cannot dim an existing one.
    const float approach=1.f-rearRamp(reach/1.5f,reach,metres);
    const float edge=std::min(reach,spareDistance);
    return std::min(approach,rearRamp(0.f,18.f,edge-metres));
}

inline float npcRearRange(float reach,float fog) {
    // Even the heavy-rain profile remains below the sea-fog transition.
    const float mist=rearRamp(.59f,.93f,fog);
    return rf::mix(std::max(reach,275.f),128.f,mist);
}

inline float npcRearIntensity(float metres,float night,float fog,float reach,float brake) {
    const float horizon=npcRearRange(reach,fog);
    const float rangeFade=1.f-rearRamp(horizon*.83f,horizon,metres);
    const float relative=metres/rf::mix(345.f,518.f,night);
    const float signal=rf::mix(.83f,1.22f,night)+brake*rf::mix(.52f,.78f,night);
    return signal*rangeFade/(1.f+relative*relative);
}

} // namespace relay::scene_detail
