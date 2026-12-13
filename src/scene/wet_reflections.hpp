#pragma once

#include "draw_helpers.hpp"
#include "graphics.hpp"

#include <algorithm>
#include <array>

namespace relay::scene_detail {

struct WetSurfaceFilm {
    float damp, asphalt, paving, pools, soil, impacts;

    WetSurfaceFilm(float wetness,float rain) {
        const float moisture=rf::clamp(wetness);
        impacts=smooth(.015f,.88f,rain);
        damp=smooth(.012f,.63f,moisture);
        const float sheet=moisture+.50f*moisture*(1.f-moisture)*impacts;
        asphalt=smooth(.09f,.86f,sheet);
        paving=smooth(.035f,.84f,sheet);
        pools=smooth(.14f,.74f,moisture);
        soil=smooth(.045f,.84f,moisture);
    }

    float rippleStrength() const { return (.08f+.98f*impacts)*pools; }

    void coatAsphalt(gfx::Material& material,StreetReflections street,float parallaxFade) const {
        const auto band=unsigned(street);
        material.indirectSpecular=std::array{0.f,.064f,.096f,.11f}[band]+
            asphalt*std::array{0.f,.44f,.755f,.82f}[band];
        material.wetness*=damp*std::array{.26f,.64f,.87f,.98f}[band];
        material.clearcoat=asphalt*std::array{0.f,.13f,.35f,.53f}[band];
        const float smoothFilm=std::array{.47f,.335f,.214f,.184f}[band];
        material.clearcoatRoughness=rf::mix(.49f,smoothFilm+.060f*impacts,asphalt);
        // Water levels the smallest aggregate while the retention map keeps the larger patches.
        material.normalScale*=1.f-.53f*asphalt;
        material.detail.relief*=1.f-.66f*asphalt;
        material.detail.roughness*=1.f-.64f*asphalt;
        material.parallaxDepthMetres*=parallaxFade*(1.f-.81f*asphalt);
    }

    void coatPaving(gfx::Material& material,StreetReflections street,bool outdoors) const {
        const float film=outdoors?paving:1.f;
        material.indirectSpecular=film*std::array{0.f,.35f,.77f,1.f}[unsigned(street)];
        material.clearcoat*=film;
        material.wetness*=film;
        if (street==StreetReflections::Off) {
            material.wetness=material.clearcoat=0.f;
        } else if (street==StreetReflections::Basic) {
            material.wetness*=.52f;
        } else {
            const bool hybrid=street==StreetReflections::Hybrid;
            if (hybrid) material.wetness=std::min(.97f,material.wetness*1.065f);
            const float leveling=hybrid?(outdoors?.41f:.28f):(outdoors?.29f:.16f);
            material.clearcoatRoughness*=1.f-leveling*film;
            if (outdoors) {
                material.clearcoatRoughness+=.046f*film*impacts;
                material.normalScale*=1.f-.34f*film;
            }
        }
    }

    void coatPools(gfx::Material& material,StreetReflections street) const {
        const auto band=unsigned(street);
        material.indirectSpecular=pools*std::array{0.f,.45f,.87f,1.f}[band];
        const float smoothPool=std::array{.76f,.32f,.145f,.086f}[band];
        material.roughness=rf::mix(.78f,smoothPool+.063f*impacts,pools);
        material.wetness=std::array{0.f,.46f,.73f,.89f}[band]*pools;
        material.clearcoat=std::array{0.f,.31f,.68f,.86f}[band]*pools;
        material.clearcoatRoughness=rf::mix(.24f,.071f+.078f*impacts,pools);
        material.albedo=blend({.15f,.158f,.169f,1},material.albedo,pools);
    }
};

} // namespace relay::scene_detail
