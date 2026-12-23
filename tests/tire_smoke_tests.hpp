#pragma once

#include "vehicle/tire_smoke.hpp"
#include "scene/street_ink.hpp"
#include <stdexcept>

namespace relay {

inline void testTireSmoke() {
    constexpr float step=1.f/120.f;
    const auto check=[](bool pass,const char* why) { if (!pass) throw std::runtime_error(why); };
    const auto run=[](Wheel& w,float slip,unsigned steps) {
        for (unsigned n=0;n<steps;++n) vehicle_detail::updateTreadSmoke(w,slip,.265f,1.f/120.f);
    };
    Wheel source;
    source.grounded=true;
    source.normalLoad=3500.f;
    source.longitudinalSlipSpeed=12.f;
    source.longitudinalForce=3000.f;
    auto hot=source;
    run(hot,4.f,2);
    check(hot.rubberSmoke==0.f && hot.treadRiseK>0.f,"Brief wheel slip bypassed tire heating");
    run(hot,4.f,90);
    check(hot.rubberSmoke>.5f,"Sustained dry wheelspin did not smoke");
    for (Surface type:{Surface::Wet,Surface::WetConcrete,Surface::Grass,Surface::Earth,Surface::Gravel}) {
        auto tire=hot;
        tire.surface.surface=type;
        run(tire,4.f,1);
        check(tire.rubberSmoke==0.f,"Rubber smoke appeared on wet or loose ground");
    }
    auto wet=hot;
    wet.surface.waterDepth=.0004f;
    run(wet,4.f,40);
    check(wet.treadRiseK<5.f && wet.rubberSmoke==0.f,"Water did not quench the hot tread");
    auto airborne=hot;
    airborne.grounded=false;
    run(airborne,4.f,1);
    check(!airborne.rubberSmoke,"An airborne spinning wheel emitted smoke");
    auto regained=hot;
    run(regained,.8f,1);
    check(!regained.rubberSmoke && regained.treadRiseK>0.f,"Fresh smoke continued after grip returned");
    auto unloaded=source;
    unloaded.normalLoad=0.f;
    run(unloaded,4.f,120);
    check(!unloaded.rubberSmoke && !unloaded.treadRiseK,"An unloaded wheel generated frictional heat");
    auto lateral=source;
    lateral.longitudinalSlipSpeed=0.f;
    lateral.lateralSpeed=13.f;
    lateral.lateralForce=2700.f;
    run(lateral,4.f,120);
    check(!lateral.treadRiseK,"A lateral force in the direction of slip generated heat");
    lateral.lateralForce=-2700.f;
    run(lateral,4.f,120);
    check(lateral.rubberSmoke>.5f,"A sustained sideways scrub did not smoke");
    auto brake=source;
    brake.groundSpeed=18.f;
    brake.longitudinalSlipSpeed=-18.f;
    brake.longitudinalForce=-3000.f;
    run(brake,5.f,90);
    check(brake.rubberSmoke>.8f,"A locked tire failed to dissipate braking work");

    // Exercise the fixed-step contact solver as well as the isolated heat model.
    struct Pad final : TerrainSurface {
        bool wet=false;
        float elevation(float,float) const override { return 0.f; }
        GroundSample ground(float,float,bool) const override {
            const auto type=wet?Surface::Wet:Surface::Asphalt;
            const auto& s=surfaceSpec(type);
            return {0.f,{0,1,0},{type,s.grip,s.rolling,s.loose,s.peakRatio,s.peakAngle,s.slidingGrip,
                wet?.0013f:0.f}};
        }
        GroundSample tirePatch(V3,V3,float,float) const override { return ground(0.f,0.f,false); }
    } pad;
    jsd::PhysicsWorld world(V3{0,-9.80665f,0},1);
    constexpr auto model=CarClass::SolsticeR;
    Vehicle car(world,model,{},carSpec(model).color,15.f);
    const auto tick=[&](Control c) {
        world.clearForces(car.body);
        car.apply(world,pad,c,step);
        world.step(step);
        car.finishTick(world);
    };
    for (bool rain:{false,true}) {
        pad.wet=rain;
        car.place(world,{0,0,0},{0,0,1});
        for (unsigned n=0;n<64;++n) tick({});
        bool rear=false;
        for (unsigned n=0;n<180;++n) {
            tick({.throttle=1.f,.brake=1.f});
            check(!car.wheels[0].rubberSmoke && !car.wheels[1].rubberSmoke,
                "The stationary front axle smoked during a rear-wheel burnout");
            rear|=car.wheels[2].rubberSmoke>.05f || car.wheels[3].rubberSmoke>.05f;
        }
        check(rear!=rain,"Dry and wet burnouts did not select different tire effects");
    }
    // At road speed the wheels already match the road before braking or
    // accelerating. A stationary wheel at this speed would simulate a lockup.
    pad.wet=false;
    for (bool braking:{false,true}) {
        car.place(world,{0,0,0},{0,0,1});
        for (unsigned n=0;n<64;++n) tick({});
        const float speed=braking?24.f:58.f;
        world.velocity(car.body,{0,0,speed});
        car.finishTick(world);
        for (unsigned i=0;i<4;++i) car.wheels[i].omega=speed/car.spec().radius(i<2);
        car.gear=braking?2:4;
        for (unsigned n=0;n<180;++n) {
            tick(braking?Control{.brake=1.f}:Control{.throttle=.6f});
            for (const auto& wheel:car.wheels)
                check(!wheel.rubberSmoke,"Normal driving or ABS braking emitted tire smoke");
        }
    }
    std::vector<rf::gfx::ParticleSprite> sprites;
    scene_detail::drawInkFlame(sprites,{},{0,0,-1},0.f,12.);
    check(sprites.empty(),"An inactive exhaust emitted NOS effects");
    scene_detail::drawInkFlame(sprites,{},{0,0,-1},1.f,12.);
    check(sprites.size()==1u && sprites.front().style==rf::gfx::ParticleStyle::InkFlame &&
        sprites.front().color.r>sprites.front().color.g && sprites.front().color.g>sprites.front().color.b &&
        rf::length(sprites.front().position)<.25f,"NOS must stay warm and confined to the outlet");
}

} // namespace relay
