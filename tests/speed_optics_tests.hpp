#pragma once

#include "scene/driving_optics.hpp"
#include "vehicle.hpp"

#include <cmath>
#include <stdexcept>

namespace relay::test {

inline void speedOptics(const TerrainSurface& pad) {
    using namespace scene_detail;
    const auto require=[](bool pass,const char* message) {
        if (!pass) throw std::runtime_error(message);
    };
    for (const bool mounted:{false,true}) {
        for (const float base:{38.f,46.f,88.f}) {
            float previous=base,previousRatio=1.f;
            require(travelFov(base,roadZoom(16.f),mounted)==base,"Low-speed lens changed");
            for (float speed:{25.f,40.f,55.f,70.f,85.f,100.f,125.f}) {
                const auto lens=travelFov(base,roadZoom(speed),mounted);
                const auto nitrous=travelFov(base,roadZoom(speed),mounted,1.f);
                const auto light=minimalBoostFov(lens,mounted,roadZoom(speed),1.f);
                require(minimalBoostFov(lens,mounted,0.f,0.f)==lens && light>lens*.88f &&
                        light<minimalBoostFov(lens,mounted,roadZoom(speed),.5f) && light<lens-.8f &&
                        minimalBoostFov(base,mounted,0.f,1.f)<base-.6f,
                        "Minimal NOS must zoom in smoothly from launch to full speed");
                const float magnification=std::tan(lens*rf::pi/360.f)/std::tan(nitrous*rf::pi/360.f);
                require(nitrous>base*.75f && nitrous<lens && lens<previous && magnification>previousRatio,
                    "Travel zoom or the nitrous multiplier stalled or changed direction at speed");
                previous=lens;
                previousRatio=magnification;
            }
        }
    }

    // Sample one loaded top-gear tick at each speed. Hold wheel and road
    // speeds in agreement so the governor, rather than slip, limits torque.
    jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
    Tune tune;
    tune.parts[unsigned(UpgradePart::Nitrous)]=UpgradeTier::Performance;
    Vehicle car(world,productionCar,tune,carSpec(productionCar).color,15.f);
    car.setAutomatic(false);
    const auto& spec=car.spec();
    const float limit=spec.upgrades.speedLimit;
    require(limit>40.f && car.hasNitrous(),"The test car needs a governed engine and a nitrous kit");
    const auto applied=[&](float ratio,float button,float bottle) {
        car.place(world,V3{},V3{0,0,1});
        car.gear=spec.gearCount;
        const float speed=limit*ratio;
        world.velocity(car.body,{0,0,speed});
        car.finishTick(world);
        for (unsigned i=0;i<car.wheels.size();++i) {
            auto& wheel=car.wheels[i];
            wheel.grounded=true;
            wheel.normalLoad=2700.f;
            wheel.omega=speed/spec.radius(i<2);
        }
        car.rpm=car.wheels[0].omega*car.driveRatio()*30.f/rf::pi;
        car.throttle=car.overdrive=1.f;
        car.nitrousKg=bottle;
        car.apply(world,pad,{.throttle=1.f,.overdrive=button},1.f/120.f);
        return car.engineLoad();
    };
    require(applied(1.02f,1.f,1.f)>.5f && car.nitrousFlow>.8f && car.nitrousKg<1.f,
        "Injection could not pull through the stock governor");
    require(applied(1.051f,1.f,1.f)==0.f && car.nitrousFlow==0.f && car.nitrousKg==1.f,
        "Boost continued to add torque or consume nitrous above the temporary speed limit");
    require(applied(1.02f,0.f,1.f)==0.f && applied(1.02f,1.f,0.f)==0.f &&
        spec.upgrades.speedLimit==limit,"Boost headroom survived valve closure or an empty bottle");
}

} // namespace relay::test
