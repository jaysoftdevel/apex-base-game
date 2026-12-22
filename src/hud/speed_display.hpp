#pragma once
#include "units.hpp"
#include <algorithm>
#include <cmath>

namespace relay {
// A Schmitt trigger in display units holds the last digit across vibration
// at a rounding boundary. Large speed changes still take effect in one frame.
class SpeedDisplay {
    int value_=-1;
    UnitSystem units_=UnitSystem::Metric;
public:
    int sample(float metresPerSecond,UnitSystem units) {
        const float converted=units::speed(metresPerSecond,units);
        const float raw=std::isfinite(converted)?std::clamp(converted,0.f,550.f):0.f;
        if (value_<0 || units_!=units || raw<.35f || std::abs(raw-float(value_))>=.78f) {
            value_=int(std::lround(raw));
            units_=units;
        }
        return value_;
    }
};
}
