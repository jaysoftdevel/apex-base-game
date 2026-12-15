#pragma once

namespace relay {
class Vehicle;
struct CityStreet;

struct LaneIndicator {
    void update(const Vehicle&,float dt,const CityStreet* routeStreet=nullptr);
    unsigned lit() const;

    float sampleDelay{},remaining{},phase{};
    int side{};
};
}
