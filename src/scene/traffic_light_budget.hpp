#pragma once

#include "runtime_budget.hpp"
#include "draw_helpers.hpp"

namespace relay::scene_detail {

inline constexpr float trafficLowBeamReach=118.f;
inline constexpr float trafficHeadlampActivation=158.f;

// Only the illumination thrown by other vehicles uses the shorter range.
// Keep emitter visibility tied to the traffic horizon, even under load.
struct TrafficLightBudget {
    float beamReach=trafficLowBeamReach,activation=trafficHeadlampActivation,floorReach=38.f,treadReach=19.f;
    float fade(float metres) const {
        return 1.f-smooth(activation*.75f,activation,metres);
    }
    float tread(float metres) const {
        return treadReach>0.f?1.f-smooth(treadReach==19.f?11.f:5.5f,treadReach,metres):0.f;
    }
};
inline TrafficLightBudget trafficLightBudget(const RuntimeBudget& budget,unsigned geometry) {
    const float load=budget.pressure();
    if (budget.minimal()) return {rf::mix(39.f,29.f,load),rf::mix(65.f,49.f,load),17.f,0.f};
    if (budget.performance()) return {rf::mix(65.f,46.f,load),rf::mix(102.f,76.f,load),
                                     geometry>=2u?27.f:21.f,10.f};
    return {trafficLowBeamReach,trafficHeadlampActivation,geometry>=2u?38.f:24.f,19.f};
}

} // namespace relay::scene_detail
