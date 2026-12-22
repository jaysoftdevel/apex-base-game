#pragma once
#include "vehicle.hpp"
#include <algorithm>
#include <cmath>

namespace relay::drive_clearance {
struct Envelope {
    V3 center,forward,velocity;
    float length,width;
    V3 right() const { return {forward.z,0.f,-forward.x}; }
    float radius(V3 axis) const {
        return .5f*(length*std::abs(rf::dot(forward,axis))+width*std::abs(rf::dot(right(),axis)));
    }
};

inline Envelope envelope(const Vehicle& car,V3 direction) {
    const auto& spec=car.spec();
    return {car.state.position-direction*spec.massCenter(),rf::normalized(V3{direction.x,0.f,direction.z}),
            car.state.velocity,spec.length,spec.width};
}

// Intersect time intervals on both vehicles' separating axes. A lane change
// can cross an entire vehicle between the current and predicted endpoints.
// This is an early brake request only. The solver still handles all contacts.
inline bool closing(const Envelope& follower,const Envelope& lead,float seconds) {
    const auto d=lead.center-follower.center;
    const auto v=lead.velocity-follower.velocity;
    if (rf::dot(d,follower.forward)<.1f || rf::dot(d,v)>=0.f) return false;
    float first=0.f,last=seconds;
    const auto overlap=[&](V3 axis,float span) {
        const float gap=rf::dot(d,axis),rate=rf::dot(v,axis);
        if (std::abs(rate)<.001f) return std::abs(gap)<=span;
        const float a=(-span-gap)/rate,b=(span-gap)/rate;
        first=std::max(first,std::min(a,b));
        last=std::min(last,std::max(a,b));
        return first<=last;
    };
    if (!overlap({0,1,0},2.55f)) return false;
    for (const auto axis:{follower.forward,follower.right(),lead.forward,lead.right()})
        if (!overlap(axis,follower.radius(axis)+lead.radius(axis)+.46f)) return false;
    return true;
}
} // namespace relay::drive_clearance
