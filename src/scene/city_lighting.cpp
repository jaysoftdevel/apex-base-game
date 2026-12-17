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
                                          const Race* race,float alpha,bool preloadView) {
    cityStreamEye_=camera.position;
    cityStreamAhead_=camera.position+camera.direction*55.f;
    auto& world=*city_;
    auto environment=world.environment;
    environment.useReflectionGeometry=true;
    const auto& graphics=renderer_.settings().effective;
    environment.contactShadows=graphics.shadows>=gfx::Quality::High && options_.localLights>=2u;
    camera.farPlane=std::max({camera.farPlane,streetLampVisibility,
        buildingViewDistance(std::max(cityMinimumViewDistance,graphics.viewDistance),options_.materialDetail>=3)});
    const ViewBounds view(camera,aspect_);
    cityStreamGuard_=view.textureGuard(camera,aspect_,buildingTextureReach);
    const auto light=applyCityEnvironment(environment,weather,graphics,world.sunset,options_.atmosphere,
        options_.clouds,options_.haze);
    const auto& layout=cityLayout();
    const float urban=layout.urbanDensity(car);
    const V3 toCentre{680.f-camera.position.x,0.f,480.f-camera.position.z};
    const float distance=rf::length(toCentre);
    const float night=1.f-smooth(-.21f,-.025f,environment.sunDirection.y);
    if (options_.atmosphere && night>0.f) {
        const float scatter=night*(.23f+.77f*std::max(urban,1.f-smooth(500.f,4600.f,distance)))*
            (.84f+.46f*weather.cloud+.22f*weather.rain);
        // Blend the city dome through the centre so its horizon cannot flip between frames.
        environment.horizonGlowDirection=distance>1.f?toCentre*(smooth(30.f,330.f,distance)/distance):V3{};
        environment.horizonGlow=colored(blend({.047f,.030f,.063f,1},{.028f,.039f,.077f,1},urban),scatter);
    }
    // Let pavement radiance return softly onto walls and undersides using the
    // existing hemisphere term. Wet pavement absorbs more diffuse fill.
    const float pavementBounce=light.streetLamps*rf::mix(.26f,.73f,urban)*
        rf::mix(1.f,.62f,weather.wetness);
    environment.groundColor=blend(environment.groundColor,{.110f,.077f,.057f,1.f},pavementBounce);
    const float port=1.f-smooth(24.f,128.f,layout.waterDistance(car.x,car.z));
    environment.groundColor=blend(environment.groundColor,{.024f,.055f,.066f,1.f},night*port*.56f);
    environment.horizonGlow=blend(environment.horizonGlow,{.013f,.058f,.067f,1.f},port*night*.74f);
    // Average the aperture around the windscreen, including the direction of
    // travel. Only metering changes here. Geometry retains its local lighting.
    if (graphics.autoExposure) {
        const auto axis=V3{camera.direction.x,0.f,camera.direction.z};
        const auto right=V3{axis.z,0.f,-axis.x};
        float cover=0.f;
        for (int j=-1;j<=1;++j) for (int i=-1;i<=1;++i) {
            const auto eye=car+axis*(3.25f+float(j)*6.f)+right*(float(i)*3.2f);
            const auto span=layout.highway().contact(eye+V3{0,34.f,0},0.f);
            if (!span) continue;
            const float gap=span->height-eye.y;
            cover+=smooth(1.7f,4.f,gap)*(1.f-smooth(13.f,34.f,gap))*
                (i==0?.50f:.25f)*(j==0?.50f:.25f);
        }
        environment.exposureKey*=1.f+rf::mix(.13f,.069f,night)*cover;
    }
    const auto& caps=renderer_.capabilities();
    const bool capturesReflectionViews=!caps.nativeDirect3D12 && !caps.nativeDirect3D11;
    bool planarWater=false;
    if ((capturesReflectionViews || graphics.shadows!=gfx::Quality::Off) && graphics.reflections>=gfx::Quality::Medium &&
        streetReflections(options_,graphics)==StreetReflections::Hybrid &&
        cityLayout().waterDistance(camera.position.x,camera.position.z)<78.f) {
        // The extra margin preserves the reflection through wave displacement and camera jitter.
        planarWater=std::ranges::any_of(world.planarWaterBatches,[&](unsigned index) {
            const auto& water=world.batches[index];
            return view.sees(water.center,water.halfExtent,graphics.viewDistance,1.25f);
        });
    }
    if (capturesReflectionViews && planarWater) environment.reflectionPlaneHeight=CityLayout::waterLevel;
    // Both backends bound their sun maps even when the horizon extends much farther.
    const float shadowDistance=environment.sunIntensity>(capturesReflectionViews?0.f:.005f)?
        std::min(environment.shadowDistance,capturesReflectionViews?250.f:220.f):0.f;
    const float shadowReceiverLead=std::min(26.f,std::abs(roadSpeed)*.30f);
    const OutdoorLight outdoor{weather,light.fixtures,light.streetLamps,environment.sunDirection,
        shadowDistance,shadowReceiverLead,planarWater,race,alpha,std::clamp(dt,0.f,.1f),preloadView};
    environment.deltaSeconds=std::min(.1f,dt);
    environment.speedEffects=speedEffects;
    const float speedExposure=rf::mix(.16f,1.21f,smooth(5.f,60.f,roadSpeed));
    const float cameraExposure=rf::mix(1.f,.24f,smooth(0.f,.85f,inspect));
    const float boostExposure=1.f-.35f*rf::clamp(speedEffects.radialBlur);
    environment.motionBlurScale=graphics.motionBlur!=gfx::Quality::Off && graphics.motionBlurStrength>0.f?
        speedExposure*cameraExposure*boostExposure:0.f;
    renderer_.begin(camera,environment);
    primeCityView(camera);
    drawWorld(world,camera,environment.atmosphere.time,car,&outdoor);
    if (race) drawParkedCars(race->parkedTraffic(),view,weather.wetness);
    const float roadFilm=streetReflections(options_,graphics)==StreetReflections::Off?
        0.f:smooth(.24f,.83f,weather.wetness);
    return {light.headlamps,light.beamScattering,1.f-smooth(-.10f,.055f,weather.sunDirection().y),roadFilm};
}

void Scene::drawTurnLights(const VehicleArt& art,unsigned lod,const Mat4& pose,const VehicleLook& look,
                          V3 eye,float distance,unsigned carIndex) {
    if (!look.indicators || distance>=108.f) return;
    const auto& damage=*look.damage;
    constexpr Color amber{1.f,.34f,.038f,1.f};
    for (unsigned side=0;side<2;++side) {
        if (!(look.indicators&(1u<<side))) continue;
        for (const bool front:{true,false}) {
            const float intact=art.lampOutput(damage,side,front,lod);
            if (intact<=0.f) continue;
            const auto& optic=art.lamp(front?VehicleLampKind::FrontSignal:VehicleLampKind::RearSignal,side,lod);
            const auto position=rf::transformPoint(pose,art.deformedPoint(damage,optic.position));
            const auto normal=rf::normalized(rf::transformVector(pose,optic.normal));
            const float visible=smooth(.03f,.56f,rf::dot(normal,rf::normalized(eye-position)))*
                smooth(12.f,38.f,distance)*(1.f-smooth(88.f,108.f,distance))*intact;
            if (visible>.004f) lightSprites_.push_back({position+normal*.072f,{}, {4.1f,1.30f,.07f,visible},
                std::max(.063f,optic.radius()*.88f),0.f,0.f,.063f,0.f,gfx::ParticleStyle::Light,{}});
            if (distance>=23.f) continue;
            auto light=gfx::pointLightLumens(position,19.f*intact,3.8f,amber);
            light.shadowId=vehicleLightBase+std::uint64_t(carIndex)*12u+6u+side+(front?0u:2u);
            light.sourceRadiusMetres=optic.radius();
            light.contactShadowReach=0.f;
            renderer_.light(light);
        }
    }
}

void Scene::drawCityWeather(const WeatherFrame& weather,V3 car,V3 ahead) {
    if ((weather.fog<=.50f && weather.rain<=.19f) || renderer_.settings().effective.volumetricFog<gfx::Quality::Medium) return;
    const auto position=car+ahead*13.f;
    const float coast=1.f-smooth(16.f,65.f,cityLayout().waterDistance(position.x,position.z));
    const float density=.00138f*coast*std::max(smooth(.50f,.94f,weather.fog),
        .69f*smooth(.19f,.91f,weather.rain));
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
