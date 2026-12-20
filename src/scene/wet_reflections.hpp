#pragma once

#include "draw_helpers.hpp"
#include "graphics.hpp"

#include <algorithm>
#include <array>

namespace relay::scene_detail {

struct WetSurfaceFilm {
    float damp, asphalt, paving, pools, soil, impacts;
    bool detailed;

    WetSurfaceFilm(float wetness,float rain,bool useDetailedFilm=false) : detailed(useDetailedFilm) {
        const float moisture=rf::clamp(wetness);
        impacts=smooth(.015f,.88f,rain);
        damp=smooth(.012f,.63f,moisture);
        // Drop impacts roughen the reflection but cannot drain the water
        // sheet. Let a thin film spread between the deeper puddles.
        const float sheet=moisture+.25f*moisture*(1.f-moisture);
        asphalt=smooth(.09f,.86f,sheet);
        paving=smooth(.035f,.84f,sheet);
        pools=smooth(.14f,.74f,moisture);
        soil=smooth(.045f,.84f,moisture);
    }

    static float unresolvedFilm(float distance) { return smooth(18.f,96.f,distance); }

    float rippleStrength(float distance) const {
        return (.075f+.91f*impacts)*pools*(1.f-.88f*unresolvedFilm(distance));
    }

    void coatAsphalt(gfx::Material& material,StreetReflections street,float parallaxFade,float distance) const {
        const auto band=unsigned(street);
        const float footprint=street>=StreetReflections::ScreenSpace?unresolvedFilm(distance):0.f;
        const float indirect=std::array{0.f,.064f,.13f,.145f}[band];
        const float film=asphalt*std::array{0.f,.55f,.74f,.86f}[band];
        material.indirectSpecular=rf::clamp(indirect+film*(1.f-.28f*footprint));
        material.surfaceWaterFilm=street!=StreetReflections::Off;
        material.wetness*=damp*std::array{.26f,.77f,.85f,.95f}[band];
        material.clearcoat=asphalt*std::array{0.f,.18f,.24f,.36f}[band];
        const float smoothFilm=std::array{.47f,.31f,.269f,.225f}[band];
        // Keep ground coverage in the retention map. Broaden the specular lobe
        // at distance without losing the rougher finish of road repairs.
        material.clearcoatRoughness=rf::mix(material.clearcoatRoughness,
            smoothFilm+.044f*impacts+.14f*footprint,.72f*asphalt);
        // A damp road still darkens and collects direct highlights when
        // the selected preset omits the detailed reflection passes.
        if (street<=StreetReflections::Basic) {
            // Basic already absorbs light in the water layer on all backends.
            material.albedo=colored(material.albedo,1.f-(street==StreetReflections::Off?.19f:.07f)*damp);
            material.roughness=rf::mix(material.roughness,std::max(.44f,material.roughness-.22f),asphalt);
        }
        if (detailed && street!=StreetReflections::Off) {
            // Preserve aggregate relief between puddles. The shader smooths only
            // the water normal, so the stone under a pool still scatters light.
            material.normalScale*=1.f-asphalt*(.10f+.36f*footprint);
            material.detail.relief*=1.f-.17f*asphalt;
            material.detail.roughness*=1.f-.20f*asphalt;
            // A slowly drying sheet still reflects the sky between the deeper
            // ruts. Only drop impacts cease when precipitation stops.
            material.wetness=std::min(.99f,material.wetness*(.86f+.10f*asphalt));
            material.clearcoatRoughness=rf::mix(material.clearcoatRoughness,
                .145f+.058f*impacts+.109f*footprint,.79f*asphalt);
            // Calm water resolves long neon streaks. Raindrops and distance
            // widen the highlight while retaining its integrated energy.
            material.indirectSpecular=rf::mix(material.indirectSpecular,1.f,
                asphalt*(1.f-footprint)*.35f);
        } else {
            material.normalScale*=1.f-asphalt*(.42f+.18f*footprint);
            material.detail.relief*=1.f-.66f*asphalt;
            material.detail.roughness*=1.f-.64f*asphalt;
        }
        material.parallaxDepthMetres*=parallaxFade*(1.f-.81f*asphalt);
    }

    void coatPaving(gfx::Material& material,StreetReflections street,bool outdoors,float distance) const {
        const float film=outdoors?paving:1.f;
        material.indirectSpecular=film*std::array{0.f,.35f,.77f,1.f}[unsigned(street)];
        material.clearcoat*=film;
        if (outdoors && street<=StreetReflections::Basic) {
            // Wet porous paving still absorbs diffuse light in the lightweight renderer.
            const float absorption=film*(.055f+.09f*material.wetness);
            material.albedo=colored(material.albedo,1.f-absorption);
            material.roughness=rf::mix(material.roughness,std::max(.47f,material.roughness-.11f),film);
        }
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
                const float footprint=unresolvedFilm(distance);
                material.indirectSpecular*=1.f-.22f*footprint;
                material.clearcoatRoughness+=film*(.046f*impacts+.077f*footprint);
                material.normalScale*=1.f-film*(.34f+.12f*footprint);
            }
        }
    }

    void coatPools(gfx::Material& material,StreetReflections street,float distance) const {
        const auto band=unsigned(street);
        const float footprint=street>=StreetReflections::ScreenSpace?unresolvedFilm(distance):0.f;
        material.indirectSpecular=pools*std::array{0.f,.45f,.87f,1.f}[band]*(1.f-.30f*footprint);
        const float smoothPool=std::array{.76f,.32f,.145f,.086f}[band];
        material.roughness=rf::mix(.78f,smoothPool+.063f*impacts+.15f*footprint,pools);
        material.wetness=std::array{0.f,.46f,.73f,.89f}[band]*pools;
        material.surfaceWaterFilm=street!=StreetReflections::Off;
        material.clearcoat=std::array{0.f,.31f,.68f,.86f}[band]*pools;
        material.clearcoatRoughness=rf::mix(.24f,.085f+.078f*impacts+.12f*footprint,pools);
        material.normalScale*=1.f-.80f*footprint;
        if (detailed && street==StreetReflections::Hybrid) {
            material.indirectSpecular=pools*(1.f-.18f*footprint);
            material.clearcoat=.96f*pools;
            material.wetness=.97f*pools;
            material.clearcoatRoughness=rf::mix(.24f,.069f+.10f*impacts+.133f*footprint,pools);
        }
        material.albedo=blend({.15f,.158f,.169f,1},material.albedo,pools);
    }
};

} // namespace relay::scene_detail
