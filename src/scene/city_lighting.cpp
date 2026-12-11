#include "scene.hpp"
#include "geometry.hpp"
#include "city_environment.hpp"
#include "view_bounds.hpp"

namespace relay {

using namespace scene_detail;

float Scene::cityCameraSurface(V3 position) const {
    const auto& layout=cityLayout();
    float height=city_?city_->pavingGrid.elevation(layout,position):layout.elevation(position.x,position.z);
    if (city_) {
        if (const auto deck=city_->promenade.top(position.x,position.z)) height=std::max(height,deck->height);
    }
    if (const auto deck=layout.highway().contact(position,1.20f)) height=std::max(height,deck->height);
    if (height<CityLayout::waterLevel && layout.waterDistance(position.x,position.z)<0.f)
        height=CityLayout::waterLevel;
    return height;
}
Scene::CityLighting Scene::beginCityFrame(gfx::Camera& camera,const WeatherFrame& weather,V3 car,float roadSpeed,
                                          float inspect,float dt,const gfx::SpeedEffects& speedEffects,
                                          const Race* race,float alpha) {
    cityStreamEye_=camera.position;
    cityStreamAhead_=camera.position+camera.direction*55.f;
    auto& world=*city_;
    auto environment=world.environment;
    environment.useReflectionGeometry=true;
    const auto& graphics=renderer_.settings().effective;
    const auto light=applyCityEnvironment(environment,weather,graphics,world.sunset,options_.atmosphere,
        options_.clouds,options_.materialDetail>=2,options_.haze);
    const bool capturesReflectionViews=!renderer_.capabilities().nativeDirect3D12;
    bool planarWater=false;
    if ((capturesReflectionViews || graphics.shadows!=gfx::Quality::Off) && graphics.reflections>=gfx::Quality::Medium &&
        streetReflections(options_,graphics)==StreetReflections::Hybrid &&
        cityLayout().waterDistance(camera.position.x,camera.position.z)<78.f) {
        const ViewBounds view(camera,aspect_);
        // The extra margin preserves the reflection through wave displacement and camera jitter.
        planarWater=std::ranges::any_of(world.planarWaterBatches,[&](unsigned index) {
            const auto& water=world.batches[index];
            return view.sees(water.center,water.halfExtent,graphics.viewDistance,1.25f);
        });
    }
    if (capturesReflectionViews && planarWater) environment.reflectionPlaneHeight=CityLayout::waterLevel;
    const OutdoorLight outdoor{weather,light.fixtures,light.streetLamps,
        environment.sunDirection.y,planarWater,race,alpha};
    environment.deltaSeconds=std::min(.1f,dt);
    environment.speedEffects=speedEffects;
    const float speedExposure=rf::mix(.32f,1.72f,smooth(7.f,81.f,roadSpeed));
    environment.motionBlurScale=graphics.motionBlur!=gfx::Quality::Off && graphics.motionBlurStrength>0.f?
        speedExposure*rf::mix(1.f,.28f,inspect):0.f;
    renderer_.begin(camera,environment);
    primeCityView(camera);
    drawWorld(world,camera,environment.atmosphere.time,car,&outdoor);
    return {light.headlamps,light.beamScattering};
}

void Scene::drawCarLights(const VehicleArt& art,const Mat4& pose,float distance,float headlight,float braking,const Damage& damage,
                          bool primary,const CityLighting& lighting,unsigned carIndex,bool reversing) {
    if (!primary && !options_.localLights) return;
    const std::uint64_t lightId=5100000u+std::uint64_t(carIndex)*12u;
    const auto aim=[&](V3 point,V3 deformed,V3 direction) {
        if (damage.scarCount) {
            const auto beam=art.deformedPoint(damage,point+direction*.16f)-deformed;
            if (rf::dot(beam,beam)>.001f) return rf::transformVector(pose,beam);
        }
        return rf::transformVector(pose,direction);
    };
    if (headlight>.04f) {
        const float fade=primary?1.f:1.f-smooth(25.f,49.f,distance);
        const float flux=(primary?560.f:355.f)*fade*headlight*lighting.beamPower*(1.f-damage.engine*.61f);
        for (unsigned j=0;j<2 && flux>1.f;++j) {
            const float intact=art.lampOutput(damage,j,true);
            if (intact<=0.f) continue;
            const auto point=art.headlamp(j);
            const auto deformed=art.deformedPoint(damage,point);
            const auto emitter=rf::transformPoint(pose,deformed);
            const auto direction=aim(point,deformed,{(j==0?-1.f:1.f)*(.029f+.11f*(1.f-intact)),
                -.052f-.15f*(1.f-intact),1.f});
            const float strength=intact*(primary || j==0?1.f:1.f-smooth(19.f,28.f,distance));
            if (strength<=.001f) continue;
            auto lamp=gfx::spotLightLumens(emitter,direction,flux*strength,primary?66.f:38.f,.097f,.352f,art.headlightTint());
            lamp.shadowId=lightId+j;
            lamp.sourceRadiusMetres=.068f;
            lamp.sourceSpan=rf::transformVector(pose,{.102f,0,0});
            lamp.sourceCrossSpan=rf::transformVector(pose,{0,.028f,0});
            lamp.contactShadowReach=0.f;
            lamp.fogScattering=lighting.beamScattering;
            lamp.lensFlare=fade*headlight*(1.f-damage.engine*.61f)*(primary?1.6f:1.25f)*strength;
            renderer_.light(lamp);
        }
    }
    if (reversing && (primary || distance<22.f)) {
        for (const float side:{-1.f,1.f}) {
            const float intact=art.lampOutput(damage,side>0.f,false);
            if (intact<=0.f) continue;
            const auto point=art.reverseLamp(side>0.f);
            const auto deformed=art.deformedPoint(damage,point);
            const auto emitter=rf::transformPoint(pose,deformed);
            const auto direction=aim(point,deformed,{side*.13f,-.31f,-1.f});
            const float lumens=primary?130.f:68.f*(1.f-smooth(16.f,22.f,distance));
            auto lamp=gfx::spotLightLumens(emitter,direction,lumens*intact,9.f,.30f,.71f,{1.f,.98f,.90f,1.f});
            lamp.shadowId=lightId+(side<0.f?2u:3u);
            lamp.sourceRadiusMetres=.033f;
            lamp.contactShadowReach=0.f;
            renderer_.light(lamp);
        }
    }
    if (!options_.localLights || (!primary && distance>23.f)) return;
    const float brake=smooth(.045f,.90f,braking);
    const float fade=primary?1.f:1.f-smooth(13.f,23.f,distance);
    for (unsigned side=0;side<2;++side) {
        const float strength=art.lampOutput(damage,side,false)*fade;
        const float flux=(6.1f*headlight*(.28f+.72f*lighting.beamPower)+31.f*brake)*strength;
        if (flux<.15f) continue;
        const auto lamp=art.deformedPoint(damage,art.taillamp(side));
        const auto direction=rf::transformVector(pose,{side?.06f:-.06f,-.41f,-1.f});
        auto tail=gfx::spotLightLumens(rf::transformPoint(pose,lamp+V3{0,0,-.045f}),direction,flux,
            rf::mix(2.6f,4.7f,brake),.39f,1.08f,{1.f,.074f,.033f,1.f});
        tail.shadowId=lightId+4u+side;
        tail.sourceRadiusMetres=.064f;
        tail.sourceSpan=rf::transformVector(pose,{.093f,0,0});
        tail.sourceCrossSpan=rf::transformVector(pose,{0,.026f,0});
        tail.contactShadowReach=0.f;
        tail.fogScattering=.06f;
        renderer_.light(tail);
    }
}

void Scene::drawIndicators(const VehicleArt& art,const Mat4& pose,float distance,const Damage& damage,
                           unsigned indicators,uint64_t id,unsigned carIndex,bool primary) {
    if (!indicators || distance>64.f) return;
    constexpr Color amber{1.f,.34f,.038f,1.f};
    for (unsigned side=0;side<2;++side) {
        if (!(indicators&(1u<<side))) continue;
        for (const bool front:{true,false}) {
            const float intact=art.lampOutput(damage,side,front);
            if (intact<=0.f) continue;
            const auto modeled=art.signalLamp(side,front);
            auto emitter=modeled.value_or(front?art.headlamp(side):art.taillamp(side));
            if (!modeled) {
                emitter.x+=side?.052f:-.052f;
                emitter.z+=front?.060f:-.061f;
            }
            emitter=art.deformedPoint(damage,emitter);
            const auto lampIndex=(front?0u:2u)+side;
            if (!modeled) {
                gfx::Material lens{colored(amber,.19f)};
                lens.castShadow=lens.receiveShadow=false;
                lens.temporalReactive=true;
                lens.emissive=colored(amber,4.3f*intact);
                constexpr float quarterTurn=.70710678f;
                const auto transform=pose*rf::compose(emitter,{quarterTurn,0,0,quarterTurn},{.098f,.033f,.052f});
                submit(renderer_,signalLens_,lens,transform,id+232u+lampIndex);
            }
            if ((primary || options_.localLights) && distance<25.f) {
                const auto position=rf::transformPoint(pose,emitter+V3{0,0,front?.034f:-.034f});
                const float fade=primary?1.f:1.f-smooth(12.f,25.f,distance);
                auto light=gfx::pointLightLumens(position,19.f*intact*fade,3.8f,amber);
                light.shadowId=5100006u+std::uint64_t(carIndex)*12u+lampIndex;
                light.sourceRadiusMetres=.037f;
                light.contactShadowReach=0.f;
                renderer_.light(light);
            }
        }
    }
}

void Scene::drawCityWeather(const WeatherFrame& weather,V3 car,V3 ahead) {
    if (weather.fog<=.50f || renderer_.settings().effective.volumetricFog<gfx::Quality::Medium) return;
    const auto position=car+ahead*13.f;
    const float coast=1.f-smooth(16.f,65.f,cityLayout().waterDistance(position.x,position.z));
    const float density=.0011f*coast*smooth(.50f,.94f,weather.fog);
    if (density<=.00005f) return;

    // The atmosphere already attenuates the full scene. Add a shallow moving layer at the waterline.
    gfx::FogVolume mist;
    mist.position={position.x,CityLayout::waterLevel+2.6f,position.z};
    mist.halfExtent={43.f,4.7f,43.f};
    mist.density=density;
    mist.albedo={.63f,.69f,.75f,1.f};
    mist.noiseScale=.075f;
    mist.anisotropy=.39f;
    mist.velocity=weather.wind*.25f;
    renderer_.fogVolume(mist);
}

} // namespace relay
