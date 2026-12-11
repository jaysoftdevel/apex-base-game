#pragma once

#include "vehicle.hpp"

#include <iosfwd>

namespace relay::app {

struct DrivingCondition {
    Damage wear{};
    float fuel{}, nitrous{}, dirt{}, wetness{};

    explicit DrivingCondition(const Vehicle& car);
    DrivingCondition()=default;
    void apply(Vehicle& car) const;
    void write(std::ostream& out) const;
    static DrivingCondition read(std::istream& in,const CarSpec& spec,const Tune& tune);
};

} // namespace relay::app
