#include "street_lighting.hpp"
#include "draw_helpers.hpp"
#include "race.hpp"

namespace relay::scene_detail {

StreetShadows drawStreetLights(gfx::Renderer& renderer,const WorldArt& world,const ViewBounds& view,
    const Race* race,unsigned quality,float power,bool castShadows,std::vector<gfx::ParticleSprite>& glows) {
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
    world.lampVisibility.query(inView,[&](unsigned index,const rf::VisibilityBounds& bounds) {
        const auto id=world.streetLights[index];
        if (!inView(bounds) || broken(id)) return;
        const auto& source=world.lights[id];
        const float distance=std::sqrt(lightDistanceSquared(view.origin,source.position));
        const float rangeFade=streetPoolVisibility(distance);
        if (rangeFade>0.f) {
            auto light=source;
            light.intensity*=power*rangeFade;
            // Shadow admission changes the occlusion only. The pool itself is
            // present from the edge of the view guard through the full approach.
            const float shadowFade=smooth(0.f,12.f,nearestShadows.back()-distance)*(1.f-smooth(26.f,shadowReach,distance));
            light.castShadow=castShadows && source.castShadow && shadowFade>.001f && shadows.count<shadows.volumes.size();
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
        if (distance>=streetLampVisibility || !view.frustum.intersects({source.position,{1.f,1.f,1.f}})) return;
        const float opticScale=std::clamp(source.sourceRadiusMetres/.11f,.50f,1.f);
        const float far=smooth(465.f,streetLampVisibility,distance);
        const float size=rf::mix(.29f,.80f,far)*opticScale;
        const float fade=1.f-smooth(1662.f,streetLampVisibility,distance);
        auto color=colored(source.color,4.1f);
        color.a=power*(.19f+.81f*smooth(9.f,85.f,distance))*rf::mix(1.f,.65f,far)*opticScale*fade;
        if (color.a>=.004f)
            glows.push_back({source.position+V3{0,-.055f,0},{},color,size,0.f,0.f,.10f,0.f,gfx::ParticleStyle::Light,{}});
    });
    return shadows;
}

} // namespace relay::scene_detail
