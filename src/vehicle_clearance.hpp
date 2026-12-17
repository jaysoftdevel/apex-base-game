#pragma once

#include "vehicle.hpp"

#include <algorithm>
#include <cmath>

namespace relay {

// Use the full upright vehicle envelope with traffic clearance. A transient
// sensor supplies an oriented box for the existing Jolt cast on either platform.
class RecoveryProbe {
public:
    RecoveryProbe(jsd::PhysicsWorld& world,const Vehicle& car) : world_(world),ignored_(car.body) {
        const auto& spec=car.spec();
        const float ride=spec.ride+car.setup.rideOffset+.025f;
        const float bottom=std::clamp(ride-spec.halfHeight,.065f,.13f);
        const float top=std::max(spec.height+.08f,ride+spec.halfHeight);
        height_=(top+bottom)*.5f;
        half_={spec.width*.5f+.76f,(top-bottom)*.5f,spec.length*.5f+1.18f};
        body_=world_.box({.position={0.f,-35.f,0.f},.halfExtent=half_,.rotation={},.sensor=true,
            .motion=jsd::MotionType::Kinematic});
    }
    ~RecoveryProbe() { world_.remove(body_); }
    RecoveryProbe(const RecoveryProbe&)=delete;
    RecoveryProbe& operator=(const RecoveryProbe&)=delete;

    V3 center(V3 ground) const { return ground+V3{0,height_,0}; }
    V3 halfExtent() const { return half_; }
    bool clear(V3 ground,V3 forward) {
        const float yaw=std::atan2(forward.x,forward.z)*.5f;
        const auto origin=center(ground);
        const jsd::QueryFilter filter{.ignore=ignored_};
        // A ray starting inside a solid also catches a candidate fully enclosed
        // by a convex object, where a short cast can miss the object's boundary.
        if (world_.rayCast(origin,origin+V3{0,.16f,0},filter)) return false;
        world_.teleport(body_,origin,{0.f,std::sin(yaw),0.f,std::cos(yaw)});
        return !world_.sweep(body_,forward*.28f-V3{0,.025f,0},filter) &&
               !world_.sweep(body_,forward*-.22f+V3{0,.015f,0},filter);
    }

private:
    jsd::PhysicsWorld& world_;
    jsd::Body ignored_,body_;
    V3 half_;
    float height_{};
};

} // namespace relay
