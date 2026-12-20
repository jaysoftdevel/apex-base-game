#include "scenery/junction_lighting.hpp"
#include "street_lighting.hpp"
#include "draw_helpers.hpp"
#include "race.hpp"

namespace relay::scene_detail {

void balanceStreetLampPools(WorldArt& world) {
    if (world.streetLightOverlapGain.size()==world.streetLights.size()) return;
    world.streetLightOverlapGain.assign(world.streetLights.size(),1.f);
    // Overlap weights depend on the luminaires' positions. The broader
    // illumination bounds would pull whole blocks into each neighborhood search.
    SceneVisibility emitters;
    emitters.build(unsigned(world.streetLights.size()),[&](unsigned index) {
        return rf::VisibilityBounds{world.lights[world.streetLights[index]].position,{}};
    });
    for (unsigned index=0;index<world.streetLights.size();++index) {
        const auto& optic=world.lights[world.streetLights[index]];
        const bool motorway=optic.spotPattern==gfx::SpotPattern::Roadway;
        const float reach=motorway?94.f:39.f;
        float crowd=0.f;
        emitters.query([&](const rf::VisibilityBounds& bounds) {
            return lightBoundsDistanceSquared(optic.position,bounds)<reach*reach;
        },[&](unsigned otherIndex,const rf::VisibilityBounds&) {
            if (index==otherIndex) return;
            const auto& other=world.lights[world.streetLights[otherIndex]];
            const auto delta=other.position-optic.position;
            const bool otherMotorway=other.spotPattern==gfx::SpotPattern::Roadway;
            if (std::abs(delta.y)>3.4f || motorway!=otherMotorway ||
                (motorway && rf::dot(optic.direction,other.direction)<.82f)) return;
            const float distance=std::hypot(delta.x,delta.z);
            crowd+=1.f-smooth(reach*.38f,reach,distance);
        });
        // Verge lights cover opposite halves of a junction. Neighbouring
        // signs and poles cannot substitute for illumination across its width.
        const float minimum=scenery::junctionLamp(optic)?.72f:.52f;
        world.streetLightOverlapGain[index]=std::clamp(1.f/(1.f+.71f*crowd),minimum,1.f);
    }
}

StreetShadows drawStreetLights(gfx::Renderer& renderer,const WorldArt& world,const ViewBounds& view,
    const Race* race,unsigned quality,float power,bool castShadows,const WeatherFrame& weather,
    std::vector<gfx::ParticleSprite>& glows) {
    StreetShadows shadows;
    if (power<=0.f) return shadows;
    const auto visible=[&](const rf::VisibilityBounds& bounds,float reach) {
        return lightBoundsDistanceSquared(view.origin,bounds)<reach*reach && view.frustum.intersects(bounds);
    };
    const auto broken=[&](unsigned index) {
        if (!race || index>=world.roadsideLightOwners.size()) return false;
        const auto* prop=race->roadsideProp(world.roadsideLightOwners[index]);
        return prop && prop->broken;
    };
    constexpr float shadowReach=46.f;
    std::array<float,3> nearestShadows{shadowReach,shadowReach,shadowReach};
    if (castShadows) {
        const auto nearby=[&](const rf::VisibilityBounds& bounds) { return visible(bounds,shadowReach); };
        world.lampVisibility.query(nearby,[&](unsigned index,const rf::VisibilityBounds& bounds) {
            const unsigned id=world.streetLights[index];
            const auto& light=world.lights[id];
            if (!light.castShadow || broken(id) || !nearby(bounds)) return;
            const float distance=std::sqrt(lightDistanceSquared(view.origin,light.position));
            const auto at=std::upper_bound(nearestShadows.begin(),nearestShadows.end(),distance);
            if (at==nearestShadows.end()) return;
            std::move_backward(at,nearestShadows.end()-1,nearestShadows.end());
            *at=distance;
        });
    }

    const auto inView=[&](const rf::VisibilityBounds& bounds) { return visible(bounds,streetLampVisibility); };
    // Reserve three fog volumes for industrial plumes and one for the shore.
    // The fifth nearest lamp defines the fade to keep selection continuous.
    struct MistSlot { float metres=96.f; const gfx::Light* source{}; };
    std::array<MistSlot,5> mist{};
    const float moisture=std::max(smooth(.085f,.86f,weather.rain),smooth(.21f,.90f,weather.fog));
    const bool volume=moisture>.001f && quality>=2u &&
        renderer.settings().effective.volumetricFog>=gfx::Quality::Medium;
    const bool refined=quality>=3u && renderer.settings().requested.illuminationQuality==gfx::Quality::Ultra;
    const auto& optics=renderer.settings().effective;
    const float lens=optics.bloom!=gfx::Quality::Off && quality>=2u?rf::clamp(optics.bloomStrength*8.f):0.f;
    const float film=smooth(.10f,.92f,weather.wetness);
    // Keep the emitted flux independent of dry versus wet pavement. The Max
    // surface model handles absorption. Only the path through rain and fog
    // reduces the illuminance at the street, even after the rain has stopped.
    const float poolTransmission=refined?std::exp(-.025f*moisture):rf::mix(1.f,wetStreetTransmission,film);
    const float opticalExtinction=.00036f+.0030f*smooth(.16f,.92f,weather.fog)+.00125f*weather.rain;
    world.lampVisibility.query(inView,[&](unsigned index,const rf::VisibilityBounds& bounds) {
        const auto id=world.streetLights[index];
        if (!inView(bounds) || broken(id)) return;
        const auto& source=world.lights[id];
        const float distanceSquared=lightDistanceSquared(view.origin,source.position);
        if (distanceSquared>=streetLampVisibility*streetLampVisibility) return;
        const float distance=std::sqrt(distanceSquared);
        const float rangeFade=streetPoolVisibility(distance);
        if (rangeFade>0.f) {
            auto light=source;
            const float overlap=index<world.streetLightOverlapGain.size()?world.streetLightOverlapGain[index]:1.f;
            const float pool=source.spotPattern==gfx::SpotPattern::Roadway?.59f:streetPoolScale;
            // Reserve contrast between lamp pools at intersections. Isolated
            // luminaires keep their reach without stacking multiple hot spots.
            // Maintain at least the checked wet-night lux floor on all
            // approaches. The ordinary verge lights may overlap more.
            const float separation=refined?rf::mix(scenery::junctionLamp(source)?.91f:.63f,
                .98f,smooth(.50f,1.f,overlap)):1.f;
            light.intensity*=power*rangeFade*overlap*pool*poolTransmission*separation;
            // Shadow admission changes the occlusion only. The pool itself is
            // present from the edge of the view guard through the full approach.
            const float shadowFade=castShadows && source.castShadow && shadows.count<shadows.volumes.size()?
                smooth(0.f,12.f,nearestShadows.back()-distance)*(1.f-smooth(26.f,shadowReach,distance)):0.f;
            light.castShadow=shadowFade>.001f;
            light.shadowStrength=light.castShadow?shadowFade:0.f;
            if (light.castShadow)
                shadows.volumes[shadows.count++]=gfx::detail::spotInfluence(light.position,light.direction,light.radius,light.outerCone);
            // Only resolve the last few centimetres of contact in camera
            // depth. Long rays here repeat the bumper at each sample. Fill
            // lights have no physical emitter and cannot cast a silhouette.
            light.contactShadowReach=quality>=2u && !scenery::junctionFill(source)?
                .19f*(1.f-smooth(16.f,29.f,distance)):0.f;
            // Keep the strip geometry in wet highlights beyond the near
            // pool so a receding reflection never snaps to a point source.
            const float detail=refined?1.f-smooth(86.f+70.f*film,158.f+152.f*film,distance):
                quality<=1u?0.f:1.f-smooth(63.f+19.f*film,124.f+66.f*film,distance);
            light.sourceSpan=light.sourceSpan*detail;
            light.sourceCrossSpan=light.sourceCrossSpan*detail;
            light.fogScattering=rf::clamp(light.fogScattering*detail*(1.f+.42f*weather.rain+.25f*weather.fog));
            renderer.light(light);
            if (volume && source.fogScattering>0.f && distance<mist.back().metres && light.direction.y<-.32f) {
                const auto where=std::lower_bound(mist.begin(),mist.end(),distance,
                    [](const auto& entry,float d){ return entry.metres<d; });
                std::move_backward(where,mist.end()-1,mist.end());
                *where={distance,&source};
            }
        }
        if (scenery::junctionFill(source) || !view.frustum.intersects({source.position,{1.f,1.f,1.f}})) return;
        const float opticScale=std::clamp(source.sourceRadiusMetres/.11f,.50f,1.f);
        const float far=smooth(465.f,streetLampVisibility,distance);
        const float size=std::max(rf::mix(.26f,.61f,far),distance*.00122f)*opticScale;
        const float fade=1.f-smooth(1662.f,streetLampVisibility,distance);
        const auto sightLine=view.origin-source.position;
        const float sightLength=std::sqrt(distanceSquared+sightLine.y*sightLine.y);
        const float facing=source.type==gfx::LightType::Spot?
            rf::dot(source.direction,sightLine)/std::max(.01f,sightLength):1.f;
        const float aperture=.43f+.57f*smooth(-.32f,.78f,facing);
        const float opticalDepth=sightLength*opticalExtinction;
        // Short wavelengths scatter more strongly along the path to the
        // lamp. Raindrops add neutral attenuation and leave the colour
        // temperature of nearby fixtures intact.
        const float throughAir=refined?std::exp(-opticalDepth):1.f/(1.f+opticalDepth);
        const float aerosol=refined?1.f-std::exp(-.00056f*sightLength):0.f;
        const auto lampTint=refined?Color{source.color.r*(1.f+.077f*aerosol),source.color.g,
            source.color.b*(1.f-.225f*aerosol),1.f}:source.color;
        // The cover scatters white light in its core, whereas the soft
        // aureole carries the hue of the lamp. Separate their intensities.
        // A recessed roadway lamp has relatively little side leakage.
        // Keep its hot core white at grazing angles without turning the
        // broad aureole into a second white bulb.
        const float lampGain=refined?rf::mix(4.38f,6.20f,smooth(-.21f,.54f,facing)):4.15f;
        auto color=colored(blend(lampTint,{1,1,1,1},refined?.13f:.19f),lampGain);
        color.a=power*(.26f+.74f*smooth(6.f,61.f,distance))*rf::mix(1.f,.48f,far)*opticScale*fade*aperture*throughAir;
        if (lens>0.f && distance<260.f) {
            auto spill=colored(lampTint,refined?.64f:.72f);
            spill.a=lens*power*aperture*opticScale*throughAir*(.47f+.53f*moisture)*
                smooth(3.f,15.f,distance)*(1.f-smooth(102.f,260.f,distance));
            if (spill.a>.003f) glows.push_back({source.position+V3{0,-.10f,0},{},spill,
                (refined?.84f:.74f)+.005f*distance+(refined?.71f:.42f)*moisture,0.f,0.f,.10f,0.f,gfx::ParticleStyle::Light,{}});
        }
        if (!volume && quality>=1u && moisture>.01f && distance<138.f && distance>3.f) {
            // The broad additive impostor is a fallback. Avoid duplicating
            // the aerosol pass, particularly when driving below a lamp.
            auto veil=colored(source.color,1.82f);
            veil.a=moisture*power*aperture*smooth(3.f,15.f,distance)*
                (1.f-smooth(98.f,138.f,distance))*.112f;
            if (refined) {
                // In-scatter grows along the line of sight then falls with
                // extinction. Wet ground by itself never spawns a lens veil.
                const float scatter=1.f-throughAir;
                veil.a*=throughAir*(.56f+2.35f*scatter);
            }
            if (veil.a>.002f) glows.push_back({source.position+source.direction*.43f,{},veil,
                2.45f+moisture*1.35f,0.f,0.f,.10f,0.f,gfx::ParticleStyle::Light,{}});
        }
        if (color.a>=.004f)
            glows.push_back({source.position+V3{0,-.055f,0},{},color,size,0.f,0.f,.10f,0.f,gfx::ParticleStyle::Light,{}});
    });
    if (volume) for (unsigned i=0;i<4u && mist[i].source;++i) {
        const auto& lamp=*mist[i].source;
        const float weight=smooth(0.f,14.f,mist.back().metres-mist[i].metres)*
            (1.f-smooth(59.f,96.f,mist[i].metres));
        if (weight<=.001f) continue;
        gfx::FogVolume fog;
        fog.position=lamp.position+lamp.direction*3.6f;
        fog.halfExtent={5.8f,4.35f,5.8f};
        fog.density=.0073f*power*weight*moisture;
        fog.albedo={.74f,.85f,.91f,1.f};
        fog.noiseScale=.186f;
        fog.anisotropy=.34f;
        fog.velocity=weather.wind*.34f;
        if (refined) {
            // Centre the denser aerosol on the cone. The emitter spectrum
            // supplies the faint scattered component beyond the renderer's
            // nearest volumetric-light slots. Optical density already carries
            // the distance fade, lamp power and water content.
            const float reach=std::clamp(3.45f/std::max(.32f,-lamp.direction.y),3.45f,5.25f);
            const float radius=std::clamp(reach*std::tan(std::min(.89f,lamp.innerCone))+.8f,2.4f,5.3f);
            fog.position=lamp.position+lamp.direction*reach;
            fog.halfExtent={radius,3.8f,radius};
            // Broaden the pool across the fixture instead of projecting a
            // uniform ball. Preserve the integrated optical thickness.
            const float extra=std::min(1.7f,rf::length(lamp.sourceSpan)*2.6f);
            const auto across=lamp.sourceSpan/std::max(.01f,rf::length(lamp.sourceSpan));
            fog.halfExtent.x+=extra*std::abs(across.x);
            fog.halfExtent.z+=extra*std::abs(across.z);
            fog.density*=radius/std::sqrt(fog.halfExtent.x*fog.halfExtent.z);
            fog.emission=colored(lamp.color,.082f*rf::clamp(lamp.intensity/1450.f));
            fog.anisotropy=rf::mix(.34f,.48f,weather.fog);
        }
        renderer.fogVolume(fog);
    }
    return shadows;
}

} // namespace relay::scene_detail
