#include "scene.hpp"

#include "draw_helpers.hpp"
#include "view_bounds.hpp"

namespace relay {
namespace {

Mat4 flightBasis(const airport::Aircraft& plane) {
    constexpr V3 up{0,1,0};
    const auto right=rf::normalized(rf::cross(up,plane.heading));
    const auto forward=plane.heading*std::cos(plane.pitch)+up*std::sin(plane.pitch);
    const auto vertical=rf::cross(forward,right);
    const auto u=right*std::cos(plane.bank)+vertical*std::sin(plane.bank);
    const auto v=rf::cross(forward,u);
    auto pose=Mat4::identity();
    pose.m[0]=u.x; pose.m[1]=u.y; pose.m[2]=u.z;
    pose.m[4]=v.x; pose.m[5]=v.y; pose.m[6]=v.z;
    pose.m[8]=forward.x; pose.m[9]=forward.y; pose.m[10]=forward.z;
    pose.m[12]=plane.position.x; pose.m[13]=plane.position.y; pose.m[14]=plane.position.z;
    return pose;
}

} // namespace

void Scene::drawAircraft(const WorldArt& world,const scene_detail::ViewBounds& view,const OutdoorLight& outdoor,float limit) {
    if (!world.aircraftModels[0].value || !outdoor.race) return;
    const auto traffic=outdoor.race->airTraffic();
    constexpr std::array liveries{Color{.99f,.98f,.95f,1},Color{.85f,.93f,1.f,1},
        Color{.99f,.93f,.80f,1},Color{.89f,.96f,.92f,1}};
    const float skyReach=std::min(view.farDistance,std::max(3200.f,limit*1.35f))*(1.f-.24f*outdoor.weather.fog);
    const float night=scene_detail::smooth(.06f,.65f,outdoor.fixtures);
    const auto sprite=[&](const Mat4& basis,V3 local,Color color,float radius,float opacity) {
        color.a=opacity;
        sceneSprites_.push_back({rf::transformPoint(basis,local),{},color,radius,0,0,.12f,0,gfx::ParticleStyle::Light,{}});
    };
    for (const auto& plane:traffic.planes()) {
        const auto center=plane.position+V3{0,4.2f,0};
        const auto range=plane.airborne()?skyReach:std::min(limit,1830.f);
        if (!view.sees(center,{24.f,10.f,24.f},range)) continue;
        const float distance=rf::distance(view.origin,center);
        const auto detailed=distance<490.f;
        const auto pose=flightBasis(plane);
        const auto identity=0x4152434600000000ull+plane.id*16u;
        if (!plane.airborne() || night<.87f || distance<450.f) {
            gfx::Material hull{liveries[plane.livery]};
            hull.roughness=.38f;
            hull.metallic=.16f;
            hull.clearcoat=.47f;
            hull.clearcoatRoughness=.19f;
            hull.surfaceWorld=false;
            hull.wetness=plane.airborne()?0.f:.33f*outdoor.weather.wetness;
            hull.probeReflectionsOnly=true;
            if (detailed) hull.detail={54.f,.036f,.012f,.056f};
            hull.castShadow=distance<260.f && !plane.airborne();
            scene_detail::submit(renderer_,world.aircraftModels[detailed?1u:0u],hull,pose,identity);
            if (detailed && plane.gear>.015f) {
                gfx::Material gear{};
                gear.roughness=.65f;
                gear.castShadow=hull.castShadow;
                const auto retract=rf::compose({0,2.52f*(1.f-plane.gear),0}, {}, {1.f,plane.gear,1.f});
                scene_detail::submit(renderer_,world.aircraftGear,gear,pose*retract,identity+1u);
            }
        }
        const float spread=rf::mix(.19f,1.58f,scene_detail::smooth(23.f,2250.f,distance));
        const float power=rf::mix(.24f,.89f,night)*(1.f-scene_detail::smooth(range*.82f,range,distance));
        if (power<.02f) continue;
        sprite(pose,{-17.52f,5.74f,-6.69f},{2.15f,.045f,.021f,1},spread,power);
        sprite(pose,{17.52f,5.74f,-6.69f},{.025f,1.77f,.43f,1},spread,power);
        sprite(pose,{0,4.04f,-18.48f},{1.45f,1.57f,1.69f,1},spread*.92f,power*.85f);
        if (plane.phase!=airport::FlightPhase::Docked) {
            const double seconds=outdoor.race->airTrafficClock()+double(plane.id%79u)*.089;
            const float pulse=std::clamp(1.f-static_cast<float>(std::fmod(seconds,1.37))/.17f,0.f,1.f);
            if (pulse>.018f) {
                sprite(pose,{0,5.67f,1.22f},{2.5f,.058f,.016f,1},spread*.87f,power*pulse);
                if (plane.airborne()) {
                    for (float side:{-1.f,1.f})
                        sprite(pose,{side*17.27f,5.24f,-6.52f},{2.62f,2.84f,3.0f,1},spread*1.27f,power*pulse);
                }
            }
            if (plane.gear>.86f && night>.09f)
                for (float side:{-1.f,1.f})
                    sprite(pose,{side*2.35f,2.29f,5.75f},{3.1f,2.93f,2.68f,1},spread*.85f,power*night);
        }
    }

    if (!airport::contains(view.origin,600.f)) return;
    gfx::Material metal{};
    metal.roughness=.49f;
    metal.metallic=.29f;
    for (unsigned index=0;index<airport::stands.size();++index) {
        const auto& stand=airport::stands[index];
        const auto hinge=stand.bridgeHinge();
        if (!view.sees(airport::toWorld(hinge),{10.f,4.f,10.f},640.f)) continue;
        const float reach=rf::mix(airport::bridgeRetracted,hinge.x-stand.door().x-.09f,traffic.jetways[index]);
        auto center=hinge+V3{-reach*.5f,1.12f,0};
        const auto basis=airport::worldFrame()*rf::compose(center,{}, {reach,1.f,1.f});
        scene_detail::submit(renderer_,world.jetwaySleeve,metal,basis,0x4a45545700000000ull+index);
        const Color state=traffic.jetways[index]>.98f?Color{.065f,1.72f,.28f,1}:Color{1.24f,.49f,.037f,1};
        sprite(Mat4::identity(),airport::toWorld(center+V3{-reach*.46f,.82f,1.24f}),state,.19f,.60f);
    }
}

} // namespace relay
