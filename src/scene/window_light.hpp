#pragma once

#include "view_bounds.hpp"
#include "draw_helpers.hpp"
#include <frontier/renderer.hpp>
#include <span>

namespace relay::scene_detail {

constexpr float windowLightFalloff(float distanceSquared) {
    // Surface radiance is independent of range. Projected coverage and the
    // atmosphere already attenuate distant rooms. Roll off only the last
    // part of the sightline to keep small lights from sparkling at the clip.
    constexpr float halfBrightnessDistance=4200.f;
    return 1.f/(1.f+distanceSquared/(halfBrightnessDistance*halfBrightnessDistance));
}

// Only the near strip is rasterized as a tube. A single continuous
// handoff replaces the entire cornice, including its little return ribs.
inline float filteredRoofWeight(float metres) {
    return smooth(420.f,1120.f,metres);
}

inline float mastRadiance(float metres) {
    // The light shader already integrates a subpixel lens. Growing its energy
    // with range turns the fixture into a bright block under bloom.
    return rf::mix(7.4f,.82f,smooth(330.f,1300.f,metres));
}

inline void appendRoofLighting(std::vector<gfx::ParticleSprite>& lights,
                               std::span<const RoofLightStrip> strips,const ViewBounds& view,
                               float pixelSlope,float reach,Color color,float weight,float spriteScale=1.f) {
    // Integrate the projected area of each fixed strip into overlapping
    // depth-tested light kernels. The light shader convolves their footprint
    // with a pixel. Its two Gaussian lobes have integral ~.43 * radius^2.
    for (const auto& strip:strips) {
        const auto middle=strip.first+strip.step*(.5f*float(strip.count-1u));
        const auto ray=middle-view.origin;
        const float toward=-rf::dot(ray,strip.outward);
        const float depth=rf::dot(ray,view.forward);
        if (toward<=0.f || depth<=0.f) continue;
        const float metres=rf::length(ray);
        const float fade=1.f-smooth(.86f*reach,reach,metres);
        const float radius=std::max(3.65f,2.45f*depth*pixelSlope);
        const float area=strip.sampleArea*(toward/metres);
        // Keep the sample positions and count independent of time, screen
        // coverage, light budgets and material residency. Only the integrated
        // intensity changes continuously with perspective and atmospheric loss.
        // Encode dim additive samples in RGB. A small alpha would run
        // into the particle discard threshold on low resolution displays.
        const float gain=weight*fade*area/(.436f*radius*radius);
        if (gain<=0.f) continue;
        const Color emission{color.r*gain,color.g*gain,color.b*gain,1.f};
        for (unsigned j=0;j<strip.count;++j) {
            const V3 at=strip.first+strip.step*float(j);
            lights.push_back({at,{},emission,radius*spriteScale,0.f,0.f,.10f,0.f,gfx::ParticleStyle::Light,{}});
        }
    }
}

// Removing a window mask without extinguishing its RGB source turns the
// entire wall into an emitter. Keep the two in lockstep across skyline LODs.
inline void resolveWindowLight(rf::gfx::Material& surface, float daylightFade, float radiance,
                               bool requiresMask=false) {
    // An untextured individual bulb is valid. An atlas without a dedicated
    // linear light map would instead light every wall, or display PBR data.
    const auto mask=surface.emissiveTexture.value;
    const bool invalid=requiresMask && (!mask || mask==surface.albedoTexture.value ||
        mask==surface.normalTexture.value || mask==surface.ormTexture.value);
    if (invalid || daylightFade<=0.f || radiance<=0.f) {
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
