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
        world.streetLightOverlapGain[index]=std::clamp(1.f/(1.f+.56f*crowd),.57f,1.f);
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
            light.intensity*=power*rangeFade*overlap*(source.spotPattern==gfx::SpotPattern::Roadway?.68f:.75f);
            // Shadow admission changes the occlusion only. The pool itself is
            // present from the edge of the view guard through the full approach.
            const float shadowFade=castShadows && source.castShadow && shadows.count<shadows.volumes.size()?
                smooth(0.f,12.f,nearestShadows.back()-distance)*(1.f-smooth(26.f,shadowReach,distance)):0.f;
            light.castShadow=shadowFade>.001f;
            light.shadowStrength=light.castShadow?shadowFade:0.f;
            if (light.castShadow)
                shadows.volumes[shadows.count++]=gfx::detail::spotInfluence(light.position,light.direction,light.radius,light.outerCone);
            light.contactShadowReach=0.f;
            const float detail=quality<=1u?0.f:1.f-smooth(82.f,190.f,distance);
            light.sourceSpan=light.sourceSpan*detail;
            light.sourceCrossSpan=light.sourceCrossSpan*detail;
            light.fogScattering*=detail;
            renderer.light(light);
        }
        if (!view.frustum.intersects({source.position,{1.f,1.f,1.f}})) return;
        const float opticScale=std::clamp(source.sourceRadiusMetres/.11f,.50f,1.f);
        const float far=smooth(465.f,streetLampVisibility,distance);
        const float size=rf::mix(.24f,.61f,far)*opticScale;
        const float fade=1.f-smooth(1662.f,streetLampVisibility,distance);
        const auto sightLine=view.origin-source.position;
        const float sightLength=std::sqrt(distanceSquared+sightLine.y*sightLine.y);
        const float facing=source.type==gfx::LightType::Spot?
            rf::dot(source.direction,sightLine)/std::max(.01f,sightLength):1.f;
        const float aperture=.43f+.57f*smooth(-.32f,.78f,facing);
        const float throughAir=1.f/(1.f+sightLength*opticalExtinction);
        auto color=colored(source.color,3.8f);
        color.a=power*(.07f+.93f*smooth(6.f,61.f,distance))*rf::mix(1.f,.75f,far)*opticScale*fade*aperture*throughAir;
        if (color.a>=.004f)
            glows.push_back({source.position+V3{0,-.055f,0},{},color,size,0.f,0.f,.10f,0.f,gfx::ParticleStyle::Light,{}});
    });
    return shadows;
}

} // namespace relay::scene_detail
