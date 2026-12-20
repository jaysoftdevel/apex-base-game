#pragma once
#include "vehicle.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace relay::scene_detail {

// Only the expressive layer is synthesized here. The underlying tyre spray,
// engine heat and brake dust continue to use their physical emitters.
inline void drawStreetInk(std::vector<gfx::ParticleSprite>& sprites,const Vehicle& vehicle,
        const Mat4& pose,const std::array<Wheel,4>& wheels,double seconds,float boost,unsigned quality) {
    if (!quality || vehicle.disabled()) return;
    const auto& spec=vehicle.spec();
    const float speed=rf::length(vehicle.state.velocity);
    const auto rear=rf::transformVector(pose,{0,0,-1});
    const auto side=rf::transformVector(pose,{1,0,0});
    const auto up=rf::transformVector(pose,{0,1,0});
    const auto wake=rf::normalized(rear*4.f-vehicle.state.velocity);
    const unsigned layers=quality>=3?5u:quality>=2?3u:2u;
    const float drift=rf::clamp(vehicle.driftBlend*1.35f)*rf::clamp((speed-4.f)/7.f);
    const float power=rf::clamp(boost);
    const auto phase=[&](float rate,float offset) {
        const double time=seconds*rate+offset;
        return float(time-std::floor(time));
    };
    const bool warm=vehicle.color.r>vehicle.color.b;
    const Color pigment=warm?Color{.044f,1.52f,1.8f,1}:Color{1.8f,.14f,.58f,1};
    for (unsigned bank=0;bank<2u;++bank) {
        const float sign=bank?1.f:-1.f;
        const auto& wheel=wheels[bank+2u];
        const float angle=std::abs(wheel.slipAngle);
        const float skid=rf::clamp(std::max(wheel.skid,(angle-.08f)*4.5f));
        const float smoke=wheel.grounded?drift*(.35f+.65f*skid):0.f;
        if (smoke>.035f) for (unsigned j=0;j<layers;++j) {
            const float a=phase(1.75f,.41f*bank+float(j)/layers);
            const float opacity=std::min(1.f,a*11.f)*(1.f-a*a)*smoke;
            const auto center=wheel.contact+wake*(a*std::min(4.5f,speed*.145f))+
                side*(sign*(.09f+.73f*a))+up*(.21f+.63f*a*a);
            auto ink=j%3==0?Color{1.01f,.96f,.86f,1.f}:pigment;
            ink.a=.81f*opacity;
            sprites.push_back({center,{},ink,.31f+.48f*a,sign*(a+.19f*j),0.f,.12f,a,gfx::ParticleStyle::InkSmoke,{}});
        }
        if (power<.02f || speed<4.f) continue;
        for (unsigned j=0;j<std::min(layers,3u);++j) {
            const float a=phase(2.4f,bank*.52f+j*.33333f);
            const float width=spec.width*(.57f+.14f*j);
            auto color=j==1?Color{1.85f,1.4f,.42f,1.f}:pigment;
            color.a=power*.91f*std::sin(a*rf::pi);
            const auto center=rf::transformPoint(pose,{sign*width,.12f+.21f*j,-spec.massCenter()})+
                wake*(a*4.6f)+side*(sign*.41f*a);
            sprites.push_back({center,wake*std::min(45.f,speed),color,.145f+.053f*j,0.f,.29f,.07f,a,
                               gfx::ParticleStyle::InkTrail,{}});
        }
    }
}

inline void drawInkFlame(std::vector<gfx::ParticleSprite>& sprites,V3 outlet,V3 rear,float jet,double seconds) {
    const float phase=float(std::fmod(seconds*5.,1.));
    const float size=.195f*jet;
    sprites.push_back({outlet+rear*(size*1.84f),rear*4.f,{2.9f,.26f,.052f,.97f*jet},
                       size,0.f,.42f,.036f,phase,gfx::ParticleStyle::InkFlame,{}});
}

} // namespace relay::scene_detail
