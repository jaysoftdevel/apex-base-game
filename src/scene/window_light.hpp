#pragma once

#include <frontier/renderer.hpp>

namespace relay::scene_detail {

constexpr float windowLightFalloff(float distanceSquared) {
    // Surface radiance is independent of range. Projected coverage and the
    // atmosphere already attenuate distant rooms. Roll off only the last
    // part of the sightline to keep small lights from sparkling at the clip.
    constexpr float halfBrightnessDistance=4200.f;
    return 1.f/(1.f+distanceSquared/(halfBrightnessDistance*halfBrightnessDistance));
}

// Removing a window mask without extinguishing its RGB source turns the
// entire wall into an emitter. Keep the two in lockstep across skyline LODs.
inline void resolveWindowLight(rf::gfx::Material& surface, float daylightFade, float radiance) {
    if (daylightFade<=0.f || radiance<=0.f) {
        surface.emissiveTexture={};
        surface.emissive={0,0,0,1};
        surface.filterDistantEmission=false;
        return;
    }
    const float gain=daylightFade*radiance;
    surface.emissive.r*=gain;
    surface.emissive.g*=gain;
    surface.emissive.b*=gain;
    surface.filterDistantEmission=true;
}

} // namespace relay::scene_detail
