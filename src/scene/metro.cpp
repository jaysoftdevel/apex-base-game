#include "scene.hpp"
#include "draw_helpers.hpp"
#include "view_bounds.hpp"

namespace relay {
void Scene::drawMetro(const WorldArt& world,const scene_detail::ViewBounds& view,const OutdoorLight& weather,float limit) {
    const auto& line=cityLayout().railway();
    const auto timetable=line.service(weather.weather.seconds);
    constexpr V3 up{0,1,0};
    constexpr float mid=float(Railway::carriageCount-1u)*.5f;
    const float range=std::min(limit,options_.geometry>=2u?1250.f:780.f);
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
            if (leading && weather.streetLamps>.10f && squared<95.f*95.f && beamCount<2u) {
                auto light=gfx::spotLightLumens(position+forward*9.15f+up*1.55f,
                    rf::normalized(forward-up*.07f),1580.f*weather.streetLamps,46.f,.18f,.43f,
                    gfx::lightColorTemperature(4550.f));
                light.stableDirectLighting=true;
                renderer_.light(light);
                ++beamCount;
            }
        }
    }
}
}
