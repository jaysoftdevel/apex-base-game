#include "street_lighting.hpp"
#include "draw_helpers.hpp"
#include "race.hpp"

namespace relay::scene_detail {

void drawMotorwayLights(gfx::Renderer& renderer,const WorldArt& world,const ViewBounds& view,
                        const Race* race,unsigned quality,float power) {
    if (power<=0.f) return;
    const auto visible=[&](const rf::VisibilityBounds& bounds,float reach) {
        return lightBoundsDistanceSquared(view.origin,bounds)<reach*reach && view.frustum.intersects(bounds);
    };
    const auto distanceToLamp=[&](const MotorwayLamp& lamp) {
        return std::sqrt(lightDistanceSquared(view.origin,lamp.distant.position));
    };
    const auto broken=[&](const MotorwayLamp& lamp) {
        const auto* prop=race?race->roadsideProp(lamp.roadsideSign):nullptr;
        return prop && prop->broken;
    };
    const auto detailedView=[&](const rf::VisibilityBounds& bounds) { return visible(bounds,motorwayDetailLimit); };
    const unsigned slots=std::array{1u,1u,2u,3u}[quality];
    std::array<float,4> closest{};
    closest.fill(motorwayDetailLimit);
    world.motorwayLampVisibility.query(detailedView,[&](unsigned index,const rf::VisibilityBounds& bounds) {
        const auto& lamp=world.motorwayLamps[index];
        if (!detailedView(bounds) || broken(lamp)) return;
        const auto distance=distanceToLamp(lamp);
        const auto edge=closest.begin()+slots+1u;
        const auto position=std::upper_bound(closest.begin(),edge,distance);
        if (position==edge) return;
        std::move_backward(position,edge-1u,edge);
        *position=distance;
    });

    // Far masts have their own simple pool. Busy nearby junctions cannot take their lighting slots.
    const float capacity=closest[slots];
    const auto litView=[&](const rf::VisibilityBounds& bounds) { return visible(bounds,motorwayLightActivation); };
    world.motorwayLampVisibility.query(litView,[&](unsigned index,const rf::VisibilityBounds& bounds) {
        const auto& lamp=world.motorwayLamps[index];
        if (!litView(bounds) || broken(lamp)) return;
        const float distance=distanceToLamp(lamp);
        const float rangeFade=1.f-smooth(945.f,motorwayLightActivation,distance);
        if (rangeFade<=0.f) return;
        const float blend=(1.f-smooth(174.f,motorwayDetailLimit,distance))*smooth(0.f,31.f,capacity-distance);
        if (blend<.999f && view.frustum.intersects(streetLampBounds(lamp.distant))) {
            auto distant=lamp.distant;
            distant.intensity*=power*rangeFade*(1.f-blend);
            renderer.light(distant);
        }
        if (blend<=.001f) return;
        const float emitter=quality<=1u?0.f:1.f-smooth(62.f,176.f,distance);
        for (auto beam:lamp.beams) {
            if (!view.frustum.intersects(streetLampBounds(beam))) continue;
            beam.intensity*=power*blend;
            beam.sourceSpan=beam.sourceSpan*emitter;
            beam.sourceCrossSpan=beam.sourceCrossSpan*emitter;
            renderer.light(beam);
        }
    });
}

} // namespace relay::scene_detail
