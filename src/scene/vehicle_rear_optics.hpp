#pragma once

#include <algorithm>
#include <frontier/math.hpp>

namespace relay::scene_detail {

inline float rearRamp(float start,float end,float value) {
    const float t=std::clamp((value-start)/(end-start),0.f,1.f);
    return t*t*(3.f-2.f*t);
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
