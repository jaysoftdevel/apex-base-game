#include "scenery/junction_lighting.hpp"
#include "scenery/track_lighting.hpp"
#include "street_lighting.hpp"
#include "draw_helpers.hpp"
#include "race.hpp"

namespace relay::scene_detail {

void FixtureOptics::emit(const gfx::Light& source,float power,float scale,int planes) const {
    if (power<=0.f || source.intensity<=0.f || source.type!=gfx::LightType::Spot) return;
    const auto toEye=view.origin-source.position;
    const float squared=rf::dot(toEye,toEye);
    if (squared>=reach*reach || (planes && view.frustum.clip({source.position,{.55f,.55f,.55f}},planes)==
        rf::CullingFrustum::outside)) return;
    const float distance=std::sqrt(squared);
    const float facing=rf::dot(toEye,source.direction)/std::max(.01f,distance);
    const float aperture=smooth(-.52f,.45f,facing);
    const float luminous=std::clamp(std::sqrt(source.intensity*.0026f),.32f,1.f);
    // Expand unresolved sources to a filtered pixel and reduce their
    // energy. Nearby, hand their core back to the physical diffuser.
    const float filtered=smooth(16.f,162.f,distance);
    const float glow=power*scale*opticVisibility(distance,reach)*aperture*luminous*
        (.26f+.74f*smooth(1.6f,19.f,distance))*(1.f-.32f*filtered)/(1.f+extinction*distance);
    if (glow<.004f) return;
    const float radius=std::max(std::clamp(source.sourceRadiusMetres*1.65f,.14f,.38f),
        distance*.00148f)*rf::mix(.79f,1.f,luminous);
    auto color=colored(source.color,4.35f);
    color.a=glow;
    sprites.push_back({source.position,{},color,radius,0.f,0.f,.025f,0.f,gfx::ParticleStyle::Light,{}});
}

void FixtureOptics::filter(gfx::Light& light,float distance,float range,bool economy) {
    if (light.type!=gfx::LightType::Spot) return;
    const float detail=economy?0.f:1.f-fixtureFilter(distance,range);
    light.sourceSpan=light.sourceSpan*detail;
    light.sourceCrossSpan=light.sourceCrossSpan*detail;
    light.fogScattering*=detail;
    light.lensFlare*=detail;
}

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
        if (scenery::trackLamp(optic)) continue;
        const bool motorway=optic.spotPattern==gfx::SpotPattern::Roadway;
        const float reach=motorway?94.f:39.f;
        float crowd=0.f;
        emitters.query([&](const rf::VisibilityBounds& bounds) {
            return lightBoundsDistanceSquared(optic.position,bounds)<reach*reach;
        },[&](unsigned otherIndex,const rf::VisibilityBounds&) {
            if (index==otherIndex) return;
            const auto& other=world.lights[world.streetLights[otherIndex]];
            if (scenery::trackLamp(other)) return;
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
    std::vector<gfx::ParticleSprite>& glows,const RuntimeBudget& budget) {
    StreetShadows shadows;
    if (power<=0.f || renderer.inspectionStage()<gfx::InspectionStage::Lighting) return shadows;
    const auto pools=lampPools(quality,budget);
    const bool compact=budget.active();
    castShadows=castShadows && !compact;
    const bool showOptics=renderer.inspectionStage()>=gfx::InspectionStage::Effects;
    const auto broken=[&](unsigned index) {
        if (!race || index>=world.roadsideLightOwners.size()) return false;
        const auto* prop=race->roadsideProp(world.roadsideLightOwners[index]);
        return prop && prop->broken;
    };
    constexpr float shadowReach=46.f;
    std::array<float,3> nearestShadows{shadowReach,shadowReach,shadowReach};
    if (castShadows) {
        queryLampCones(world.lampVisibility,view,shadowReach,[&](unsigned index,int) {
            const unsigned id=world.streetLights[index];
            const auto& light=world.lights[id];
            if (!light.castShadow || broken(id)) return;
            const float distance=std::sqrt(lightDistanceSquared(view.origin,light.position));
            const auto at=std::upper_bound(nearestShadows.begin(),nearestShadows.end(),distance);
            if (at==nearestShadows.end()) return;
            std::move_backward(at,nearestShadows.end()-1,nearestShadows.end());
            *at=distance;
        });
    }

    const float searchReach=showOptics?streetLampVisibility:pools.track;
    const float ordinaryReach=showOptics?opticRange(quality):pools.road;
    // Lamp shafts occupy the existing additive batch. Keep one extra
    // candidate so the last slot fades continuously as the car moves.
    const auto shaftCount=compact?(budget.minimal()?0u:2u):std::array{2u,4u,7u,10u}[quality];
    const auto shaftLimit=std::array{48.f,65.f,89.f,112.f}[quality];
    struct Shaft { float metres; const gfx::Light* source; };
    std::array<Shaft,11> shafts;
    shafts.fill({shaftLimit,nullptr});
    const auto sentinel=shafts.begin()+shaftCount;
    const float moisture=std::max(smooth(.085f,.86f,weather.rain),smooth(.21f,.90f,weather.fog));
    const bool refined=quality>=3u && renderer.settings().requested.illuminationQuality==gfx::Quality::Ultra;
    const auto& optics=renderer.settings().effective;
    const float lens=optics.bloom!=gfx::Quality::Off?rf::clamp(optics.bloomStrength*8.f):0.f;
    const float film=smooth(.10f,.92f,weather.wetness);
    // Keep the emitted flux independent of dry versus wet pavement. The Max
    // surface model handles absorption. Only the path through rain and fog
    // reduces the illuminance at the street, even after the rain has stopped.
    const float poolTransmission=refined?std::exp(-.025f*moisture):rf::mix(1.f,wetStreetTransmission,film);
    const float opticalExtinction=airExtinction(weather);
    queryLampCones(world.lampVisibility,view,searchReach,[&](unsigned index,int planes) {
        const auto id=world.streetLights[index];
        if (broken(id)) return;
        const auto& source=world.lights[id];
        const float distanceSquared=lightDistanceSquared(view.origin,source.position);
        const bool track=scenery::trackLamp(source);
        const float reach=track?searchReach:ordinaryReach;
        if (distanceSquared>=reach*reach) return;
        const float distance=std::sqrt(distanceSquared);
        // Preserve the visible bulb and glow long after its road pool
        // becomes subpixel. Full-range clusters were shading the same
        // wet pixels against lamps up to a kilometre down the road.
        const float poolReach=track?pools.track:pools.road;
        const float rangeFade=distanceSquared<poolReach*poolReach?lampPoolFade(distance,poolReach):0.f;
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
            // A whole bank of raceway projectors is authored as one strip.
            // Road spacing compensation would dim it again at the start grid.
            light.intensity*=power*rangeFade*poolTransmission*(track?1.f:overlap*pool*separation);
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
            light.contactShadowReach=!compact && quality>=2u && !scenery::junctionFill(source)?
                .19f*(1.f-smooth(16.f,29.f,distance)):0.f;
            // Keep the strip geometry in wet highlights beyond the near
            // pool so a receding reflection never snaps to a point source.
            const float detail=refined?1.f-smooth(86.f+70.f*film,158.f+152.f*film,distance):
                quality<=1u?0.f:compact?1.f-smooth(28.f,60.f,distance):
                1.f-smooth(63.f+19.f*film,124.f+66.f*film,distance);
            light.sourceSpan=light.sourceSpan*detail;
            light.sourceCrossSpan=light.sourceCrossSpan*detail;
            light.fogScattering=compact?0.f:rf::clamp(light.fogScattering*detail*(1.f+.42f*weather.rain+.25f*weather.fog));
            renderer.light(light);
            if (showOptics && shaftCount && distance<sentinel->metres && source.direction.y<-.32f &&
                source.type==gfx::LightType::Spot && !scenery::junctionFill(source)) {
                // Check the shaft, not just the bulb. It may enter the top
                // of the frame on the approach before its source is visible.
                const auto center=source.position+source.direction*3.1f;
                if (view.frustum.intersects({center,{5.f,5.f,5.f}})) {
                    const auto where=std::upper_bound(shafts.begin(),sentinel,distance,
                        [](float d,const auto& entry){ return d<entry.metres; });
                    std::move_backward(where,sentinel,sentinel+1);
                    *where={distance,&source};
                }
            }
        }
        // The small bulb is inside streetLampBounds. A shaft, in contrast,
        // can extend beyond it and still uses its own full test above.
        if (!showOptics || scenery::junctionFill(source) || (planes &&
            view.frustum.clip({source.position,{1.f,1.f,1.f}},planes)==rf::CullingFrustum::outside)) return;
        const float opticScale=std::clamp(source.sourceRadiusMetres/.11f,.50f,1.f);
        const float far=smooth(465.f,streetLampVisibility,distance);
        const float opticReach=track?streetLampVisibility:opticRange(quality);
        if (distance>=opticReach) return;
        const float fade=opticVisibility(distance,opticReach);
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
        const float alpha=power*(.26f+.74f*smooth(6.f,61.f,distance))*rf::mix(1.f,.48f,far)*opticScale*fade*aperture*throughAir;
        // A dim lamp may still contribute a flare. Decide both before
        // evaluating the second exponential and reconstructing its colour.
        const bool flareCandidate=lens>0.f && sightLength<182.f && sightLength>.1f;
        if (alpha<.004f && !flareCandidate) return;
        const float aerosol=refined?1.f-std::exp(-.00056f*sightLength):0.f;
        const auto lampTint=refined?Color{source.color.r*(1.f+.077f*aerosol),source.color.g,
            source.color.b*(1.f-.225f*aerosol),1.f}:source.color;
        // The cover scatters white light in its core, whereas the soft
        // aureole carries the hue of the lamp. Separate their intensities.
        // A recessed roadway lamp has relatively little side leakage.
        // Keep its hot core white at grazing angles without turning the
        // broad aureole into a second white bulb.
        // A coronal fringe and aperture rays are local to the same optical
        // centre. Never add a shifted copy below or in front of the fixture.
        if (flareCandidate) {
            const auto eyeRay=sightLine*(-1.f/sightLength);
            const float forward=rf::dot(view.forward,eyeRay);
            const float x=std::abs(rf::dot(view.right,eyeRay))/(std::max(.01f,forward)*view.horizontal);
            const float y=std::abs(rf::dot(view.up,eyeRay))/(std::max(.01f,forward)*view.vertical);
            const float frame=1.f-smooth(.83f,.995f,std::max(x,y));
            const float incidence=smooth(-.04f,.76f,facing)*smooth(.56f,.995f,forward);
            auto flare=colored(lampTint,refined?1.58f:1.26f);
            flare.a=lens*power*frame*incidence*opticScale*throughAir*(.56f+.44f*moisture)*
                smooth(3.f,10.f,sightLength)*(1.f-smooth(68.f,182.f,sightLength));
            if (flare.a>.003f && forward>0.f)
                glows.push_back({source.position,{},flare,.68f+.022f*sightLength,0.f,0.f,.015f,0.f,
                    gfx::ParticleStyle::LensFlare,{}});
        }
        if (alpha>=.004f) {
            const float size=std::max(rf::mix(.26f,.61f,far),distance*.00122f)*opticScale*
                (track?1.f+std::min(.65f,source.sourceRadiusMetres*1.35f):1.f);
            const float lampGain=refined?rf::mix(4.38f,6.20f,smooth(-.21f,.54f,facing)):4.15f;
            auto color=colored(blend(lampTint,{1,1,1,1},refined?.13f:.19f),lampGain);
            color.a=alpha;
            glows.push_back({source.position,{},color,size,0.f,0.f,.025f,0.f,gfx::ParticleStyle::Light,{}});
        }
    });
    for (auto i=shafts.begin();i!=sentinel && i->source;++i) {
        const auto& lamp=*i->source;
        const float weight=smooth(0.f,11.f,sentinel->metres-i->metres)*
            (1.f-smooth(shaftLimit*.65f,shaftLimit,i->metres));
        const float reach=std::min(lamp.radius,std::clamp(6.45f/-lamp.direction.y,5.f,8.5f));
        const float radius=reach*std::tan(std::clamp(lamp.innerCone*.76f,.25f,.53f));
        const float aperture=std::clamp(lamp.sourceRadiusMetres,.055f,.19f);
        auto tint=lamp.color;
        const float flux=std::clamp(lamp.intensity/950.f,.46f,1.26f);
        tint.a=power*weight*flux*(.030f+.19f*moisture)*std::exp(-i->metres*opticalExtinction);
        if (tint.a>.0015f)
            glows.push_back({lamp.position,lamp.direction*reach,tint,radius,0.f,0.f,aperture,0.f,
                gfx::ParticleStyle::LightCone,{}});
    }
    return shadows;
}

} // namespace relay::scene_detail
