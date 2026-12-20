#pragma once
#include "vehicle.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace relay::scene_detail {

// Only nitrous accents are drawn here. Tire smoke and water are emitted
// from loaded contact patches by RaceEffects, independent of body colour.
inline void drawStreetInk(std::vector<rf::gfx::ParticleSprite>& sprites,const Vehicle& vehicle,
        const Mat4& pose,double seconds,float boost,unsigned quality) {
    if (!quality || vehicle.disabled() || boost<.02f) return;
    const auto& spec=vehicle.spec();
    const float speed=rf::length(vehicle.state.velocity);
    if (speed<4.f) return;
    const auto rear=rf::transformVector(pose,{0,0,-1});
    const auto side=rf::transformVector(pose,{1,0,0});
    const auto wake=rf::normalized(rear*4.f-vehicle.state.velocity);
    const unsigned layers=quality>=2?3u:2u;
    const float power=rf::clamp(boost);
    const auto phase=[&](float rate,float offset) {
        const double time=seconds*rate+offset;
        return float(time-std::floor(time));
    };
    const bool warm=vehicle.color.r>vehicle.color.b;
    const Color pigment=warm?Color{.044f,1.52f,1.8f,1}:Color{1.8f,.14f,.58f,1};
    for (unsigned bank=0;bank<2u;++bank) {
        const float sign=bank?1.f:-1.f;
        for (unsigned j=0;j<layers;++j) {
            const float a=phase(2.4f,bank*.52f+j*.33333f);
            const float width=spec.width*(.57f+.14f*j);
            auto color=j==1?Color{1.85f,1.4f,.42f,1.f}:pigment;
            color.a=power*.91f*std::sin(a*rf::pi);
            const auto center=rf::transformPoint(pose,{sign*width,.12f+.21f*j,-spec.massCenter()})+
                wake*(a*4.6f)+side*(sign*.41f*a);
            sprites.push_back({center,wake*std::min(45.f,speed),color,.145f+.053f*j,0.f,.29f,.07f,a,
                               rf::gfx::ParticleStyle::InkTrail,{}});
        }
    }
}

inline void drawInkFlame(std::vector<rf::gfx::ParticleSprite>& sprites,V3 outlet,V3 rear,float jet,double seconds) {
    const float phase=float(std::fmod(seconds*5.,1.));
    const float size=.195f*jet;
    sprites.push_back({outlet+rear*(size*1.84f),rear*4.f,{2.9f,.26f,.052f,.97f*jet},
                       size,0.f,.42f,.036f,phase,rf::gfx::ParticleStyle::InkFlame,{}});
}

} // namespace relay::scene_detail
