#pragma once

#include "vehicle.hpp"
#include <cmath>

namespace relay {

template<class Check>
void verifyWheelSupport(Check check) {
    struct Plane final:TerrainSurface {
        float elevation(float x,float z) const override { return 7.f+.026f*x+.036f*z; }
        GroundSample ground(float x,float z,bool) const override {
            return {elevation(x,z),rf::normalized({-.026f,1.f,-.036f}),{}};
        }
        GroundSample tirePatch(V3 position,V3,float,float) const override {
            return ground(position.x,position.z,true);
        }
    } ramp;
    jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
    for (unsigned index=0;index<carModelCount;++index) {
        const auto model=CarClass(index);
        if (!playableCar(model) && !trafficVariant(model)) continue;
        Vehicle car(world,model,{},{},12.f);
        car.place(world,V3{0,7.f,0},V3{0,0,1});
        car.settleWheelContacts(ramp);
        const auto checkPose=[&](float t) {
            const auto body=car.pose(t);
            const auto wheels=car.renderWheels(t,body);
            for (unsigned i=0;i<4;++i) {
                const auto& w=wheels[i];
                const auto hub=rf::transformPoint(body,car.localWheel(i)-V3{0,w.springLength,0});
                const float clearance=rf::dot(hub-V3{0,7.f,0},w.normal)-car.spec().radius(i<2)+w.deflection;
                check(w.grounded && w.contactBlend>.99f && std::abs(clearance)<.0002f,
                      "Interpolated tyre missed the banked road plane");
            }
        };
        checkPose(0.f);
        // Rigid body advances after contact sampling. Correct only the display hubs.
        const auto original=car.wheels;
        car.state.position+=V3{.03f,.012f,.28f};
        car.state.rotation=rf::normalize({.008f,0,.005f,1});
        checkPose(.5f);
        checkPose(1.f);
        check(car.wheels[0].springLength==original[0].springLength,
              "Rendering modified the physical suspension");
        car.state.position.y+=1.f;
        const auto lift=car.renderWheels(1.f,car.pose(1.f));
        check(!lift[0].grounded && lift[0].deflection==0.f,
              "Render contact stretched past full droop on takeoff");
        car.restoreMotion(world,car.state);
        car.settleWheelContacts(ramp);
        check(std::ranges::none_of(car.wheels,[](const Wheel& w){
            return w.grounded || w.deflection>0.f || w.contactBlend>0.f;
        }),"An airborne restored vehicle retained tyre contact");
        car.place(world,V3{0,7.f,0},V3{0,0,1});
        car.damage.detached=crashPart(CrashPart::LeftFrontWheel);
        car.settleWheelContacts(ramp);
        check(!car.wheels[0].grounded && car.wheels[1].grounded,
              "Missing wheel acquired a supporting contact");
    }
}

}
