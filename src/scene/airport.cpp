#include "scene.hpp"

#include "draw_helpers.hpp"
#include "view_bounds.hpp"

namespace relay {

void Scene::drawAirport(const WorldArt& world,const scene_detail::ViewBounds& view,const OutdoorLight& outdoor,float limit) {
    drawAircraft(world,view,outdoor,limit);
    if (!world.airportBoom.value) return;

    gfx::Material boom{};
    boom.roughness=.38f;
    boom.metallic=.23f;
    const auto barriers=Race::accessBarriers();
    for (unsigned index=0;index<barriers.size();++index) {
        const auto& gate=barriers[index];
        const float reach=gate.length+.25f;
        if (!view.sees(gate.hinge,{reach,reach,reach},480.f)) continue;
        const float lift=outdoor.race?outdoor.race->gateLift(index,outdoor.alpha):0.f;
        const auto pose=rf::compose(gate.center(lift),gate.rotation(lift),airport::boomHalfExtent(gate)*2.f);
        scene_detail::submit(renderer_,world.airportBoom,boom,pose,0x6172706761746500ull+index);
        const float stop=1.f-scene_detail::smooth(.55f,.81f,lift);
        if (index<airport::entryBarrierCount && stop>.01f) {
            const float height=1.22f*stop;
            const auto post=gate.center(0.f)+V3{0,height*.5f-1.05f,0};
            const auto block=rf::compose(post,gate.rotation(0.f),{.48f,height,gate.length+.36f});
            scene_detail::submit(renderer_,world.airportBoom,boom,block,0x617270626c6f6300ull+index);
        }
        const auto pos=gate.hinge+V3{0,.23f,0}-gate.approach*.42f;
        const Color state=lift>.79f?Color{.15f,1.3f,.23f,1}:Color{1.8f,.08f,.025f,1};
        sceneSprites_.push_back({pos,{},state,.24f,0,0,.15f,0,gfx::ParticleStyle::Light,{}});
    }
    if (!airport::contains(view.origin,limit)) return;
    const float visibility=std::min(limit,rf::mix(1250.f,2050.f,outdoor.fixtures)*
        (1.f-.26f*outdoor.weather.fog));
    const auto lampColor=[](airport::LampType type) {
        switch (type) {
        case airport::LampType::Edge: return Color{1.9f,1.76f,1.53f,1};
        case airport::LampType::Threshold: return Color{.13f,1.65f,.38f,1};
        case airport::LampType::RunwayEnd: return Color{1.68f,.12f,.044f,1};
        case airport::LampType::Taxi: return Color{.13f,.64f,1.90f,1};
        case airport::LampType::Approach: return Color{2.65f,2.77f,2.86f,1};
        }
        return Color{};
    };
    world.airportLampVisibility.query([&](const rf::VisibilityBounds& bounds) {
        return view.sees(bounds.center,bounds.halfExtent,visibility+12.f,2.f);
    },[&](unsigned index,const rf::VisibilityBounds&) {
        const auto& lamp=world.airportLamps[index];
        const float distance=rf::distance(view.origin,lamp.position);
        const float pulse=airport::lampPulse(lamp,outdoor.weather.seconds);
        const float strength=rf::mix(.28f,.84f,outdoor.fixtures)*pulse*
            (1.f-scene_detail::smooth(visibility*.77f,visibility,distance));
        if (strength<.016f) return;
        auto color=lampColor(lamp.type);
        color.a=strength;
        const float radius=rf::mix(.30f,1.06f,scene_detail::smooth(65.f,1060.f,distance));
        sceneSprites_.push_back({lamp.position,{},color,radius,0.f,0.f,.14f,0.f,gfx::ParticleStyle::Light,{}});
    });
}

} // namespace relay
