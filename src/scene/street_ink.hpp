#pragma once
#include "vehicle.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace relay::scene_detail {

// A short warm core at a real exhaust outlet. The body colour, paint
// accents and drift state never generate extra streams along the car.
inline void drawInkFlame(std::vector<rf::gfx::ParticleSprite>& sprites,V3 outlet,V3 rear,float jet,double seconds) {
    if (!(jet>.01f)) return;
    jet=rf::clamp(jet);
    const float phase=float(std::fmod(seconds*5.,1.));
    const float size=.119f*jet;
    sprites.push_back({outlet+rear*(size*1.84f),rear*4.f,{2.14f,.54f,.115f,.76f*jet},
                       size,0.f,.42f,.036f,phase,rf::gfx::ParticleStyle::InkFlame,{}});
}

} // namespace relay::scene_detail
