#pragma once

#include "race.hpp"

namespace relay::wall {

// Jolt reports the initial compression impulse. On a persisted manifold
// the tyres supply the ongoing load, which is not another collision.
inline float tirePressure(const Vehicle& car,V3 normal) {
    const auto axes=rf::compose({},car.previous.rotation);
    const auto heading=rf::transformVector(axes,{0,0,1});
    const auto side=rf::transformVector(axes,{1,0,0});
    float pressure=0.f;
    for (const auto& wheel:car.wheels) {
        if (!wheel.grounded) continue;
        const auto axis=heading*std::cos(wheel.steer)+side*std::sin(wheel.steer);
        const auto forward=rf::normalized(rf::projectOnPlane(axis,wheel.normal));
        const auto force=forward*wheel.longitudinalForce+rf::cross(wheel.normal,forward)*wheel.lateralForce;
        pressure-=rf::dot(force,normal);
    }
    return std::max(0.f,pressure);
}

inline WallContact sample(const Vehicle& car,const jsd::ContactMotion& motion,bool first,float metal) {
    if (metal<0.f || motion.slidingSpeedMps<.55f) return {};
    const float sign=first?-1.f:1.f;
    const auto normal=motion.normal*sign;
    const auto tangent=motion.tangent*(-sign);
    const float mass=car.spec().mass;
    const float compression=motion.normalImpulseNs/(mass*1.35f);
    const float pressure=tirePressure(car,normal)/(mass*7.8f);
    // A grazing side contact can abrade paint under a small residual load.
    const float load=rf::clamp(.092f+.91f*std::max(compression,pressure));
    return {motion.position,normal,tangent,motion.slidingSpeedMps,load,metal};
}

inline void advance(WallContact& prior,float& gap,WallContact next,V3 position,float dt) {
    if (next.speed>0.f) {
        if (prior.speed>0.f && rf::dot(prior.normal,next.normal)>.86f &&
            rf::distance(prior.point+prior.tangent*dt,next.point)<2.7f) {
            const float rate=next.load>prior.load?74.f:18.f;
            next.load=rf::mix(prior.load,next.load,rf::dampingWeight(rate,dt));
        }
        gap=0.f;
        prior=next;
    } else if (prior.speed>0.f) {
        // Bridge a missed tick on a seam, without leaving an emitter behind
        // on a teleport, a stopped car or the opposite side of the road.
        gap+=dt;
        prior.point+=prior.tangent*dt;
        prior.load*=std::exp(-43.f*dt);
        if (gap>.03f || rf::distance(position,prior.point)>4.1f) prior={};
    }
}

} // namespace relay::wall
