#include "scene.hpp"
#include "metro_lift.hpp"
#include "street_lighting.hpp"
#include "draw_helpers.hpp"
#include "view_bounds.hpp"

namespace relay {
void Scene::drawMetro(const WorldArt& world,const scene_detail::ViewBounds& view,const OutdoorLight& weather,float limit) {
    const auto& line=cityLayout().railway();
    const auto timetable=line.service(weather.weather.seconds);
    constexpr V3 up{0,1,0};
    constexpr float mid=float(Railway::carriageCount-1u)*.5f;
    const float range=std::min(limit,options_.geometry>=2u?1250.f:780.f);
    const scene_detail::FixtureOptics optics{view,sceneSprites_,std::min(range,scene_detail::opticRange(options_.localLights)),
        scene_detail::airExtinction(weather.weather)};
    for (unsigned index=0;index<world.metroAccess.size();++index) {
        const auto& stop=world.metroAccess[index];
        const float rise=stop.liftTop.y-stop.lift.y;
        if (!view.sees((stop.lift+stop.liftTop)*.5f+up*1.35f,{1.9f,rise*.5f+1.6f,1.9f},
                       std::min(limit,185.f),1.2f)) continue;
        const auto lift=scene_detail::liftPose(weather.weather.seconds,rise,index);
        const auto frame=objectBasis(stop.lift,std::atan2(stop.axis.x,stop.axis.z));
        auto id=(1ull<<53)+0x10000ull+index*32u;
        gfx::Material steel;
        steel.albedo={.46f,.53f,.58f,1.f};
        steel.metallic=.67f;
        steel.roughness=.29f;
        steel.castLocalShadow=false;
        auto light=steel;
        light.emissive={1.6f,1.31f,.96f,1};
        auto glass=steel;
        glass.alphaMode=gfx::AlphaMode::Blend;
        glass.albedo={.17f,.36f,.42f,.31f};
        glass.castShadow=false;
        const auto box=[&](V3 p,V3 size,const gfx::Material& finish) {
            scene_detail::submit(renderer_,markerMesh_,finish,frame*rf::compose(p,{},size),id++,false);
        };
        box({0,lift.height-.046f,0},{1.87f,.092f,2.19f},steel);
        box({0,lift.height+2.40f,0},{1.87f,.14f,2.19f},steel);
        box({0,lift.height+2.31f,0},{1.69f,.04f,1.94f},light);
        for (const float side:{-1.f,1.f}) {
            box({side*.93f,lift.height+1.16f,0},{.028f,2.32f,2.19f},glass);
            box({side*.87f,lift.height+1.04f,0},{.064f,.052f,2.14f},steel);
            for (float end:{-1.f,1.f}) {
                const float level=end>0.f?0.f:rise;
                const float opening=end>0.f?lift.streetDoor:lift.platformDoor;
                // The two landing doors only follow the cab at their own floor.
                const float x=side*(.359f+.52f*opening);
                box({x,level+1.12f,end*1.18f},{.707f,2.24f,.043f},steel);
                box({x,lift.height+1.13f,end*1.079f},{.707f,2.26f,.038f},glass);
                box({side*.84f,lift.height+1.16f,end*1.088f},{.17f,2.32f,.048f},steel);
            }
        }
    }
    // A single shared tread mesh. The two belts run in opposite directions
    // and telescope into the comb plates without protruding over the landing.
    gfx::Material tread;
    tread.roughness=.38f;
    tread.metallic=.55f;
    tread.castShadow=tread.castLocalShadow=false;
    for (std::size_t k=0;k<world.escalators.size();++k) {
        const auto& belt=world.escalators[k];
        if (!view.sees((belt.bottom+belt.top)*.5f,{3.4f,2.1f,3.4f},std::min(limit,88.f),1.2f)) continue;
        const auto d=belt.top-belt.bottom;
        const float spacing=rf::flatDistance(belt.top,belt.bottom)/float(belt.steps);
        const float dy=d.y/float(belt.steps);
        const float yaw=std::atan2(d.x,d.z);
        const float cycle=float(weather.weather.seconds)*.50f/std::sqrt(spacing*spacing+dy*dy);
        const float progress=(cycle-std::floor(cycle))*(belt.ascending?1.f:-1.f);
        for (int i=-1;i<=int(belt.steps);++i) {
            const float edge=float(i)+progress;
            const float a=std::max(0.f,edge),b=std::min(float(belt.steps),edge+1.f);
            if (b-a<.004f) continue;
            auto p=belt.bottom+d*((a+b)*.5f/float(belt.steps));
            p.y=belt.bottom.y+dy*b;
            const auto pose=objectBasis(p,yaw)*rf::compose({}, {},{.965f,dy+.067f,spacing*(b-a)});
            scene_detail::submit(renderer_,world.escalatorStep,tread,pose,(1ull<<53)+k*64u+unsigned(i+1),false);
        }
    }
    unsigned beamCount=0;
    for (const auto& train:timetable.trains()) {
        const auto center=line.trackPoint(train.distance,train.reverse);
        const float reach=range+mid*Railway::spacing;
        if (!view.sees(center+up*2.08f,{49.f,4.6f,49.f},reach,1.3f)) continue;
        const float direction=train.reverse?-1.f:1.f;
        for (unsigned index=0;index<Railway::carriageCount;++index) {
            const float distance=train.distance+(mid-float(index))*Railway::spacing*direction;
            const auto back=line.trackPoint(distance-6.3f*direction,train.reverse);
            const auto front=line.trackPoint(distance+6.3f*direction,train.reverse);
            const auto position=(back+front)*.5f;
            const auto delta=position-view.origin;
            const float squared=rf::dot(delta,delta);
            if (squared>range*range || !view.sees(position+up*2.09f,{9.5f,3.3f,9.5f},range,1.2f)) continue;

            const bool leading=index==0u,tail=index+1u==Railway::carriageCount;
            const bool cab=leading || tail;
            const bool detailed=squared<150.f*150.f;
            const auto forward=rf::normalized((front-back)*(tail?-1.f:1.f));
            const auto right=rf::normalized(rf::cross(up,forward));
            const auto vertical=rf::cross(forward,right);
            Mat4 model;
            model.m={right.x,right.y,right.z,0.f,vertical.x,vertical.y,vertical.z,0.f,
                forward.x,forward.y,forward.z,0.f,position.x,position.y,position.z,1.f};
            const auto& parts=world.metroCars[unsigned(detailed)][unsigned(cab)];
            const auto id=(1ull<<52)+uint64_t(train.id)*64u+index*8u;
            for (std::size_t part=0;part<parts.size();++part) {
                auto material=parts[part].material;
                if (parts[part].marker && tail) {
                    material.albedo={.68f,.052f,.025f,1.f};
                    material.emissive={1.85f,.075f,.024f,1.f};
                }
                material.castShadow&=squared<235.f*235.f;
                material.castLocalShadow=false;
                scene_detail::submit(renderer_,parts[part].mesh,material,model,id+part,squared<180.f*180.f);
            }
            if (leading && weather.streetLamps>0.f) {
                auto light=gfx::spotLightLumens(position+forward*9.15f+up*1.55f,
                    rf::normalized(forward-up*.07f),1580.f*weather.streetLamps,46.f,.18f,.43f,
                    gfx::lightColorTemperature(4550.f));
                optics.emit(light,weather.streetLamps);
                const auto delta=light.position-view.origin;
                const float distance=std::sqrt(rf::dot(delta,delta));
                if (beamCount>=2u || distance>=155.f) continue;
                light.intensity*=1.f-scene_detail::smooth(75.f,155.f,distance);
                scene_detail::FixtureOptics::filter(light,distance,155.f,options_.localLights==0u);
                light.stableDirectLighting=true;
                renderer_.light(light);
                ++beamCount;
            }
        }
    }
}
}
