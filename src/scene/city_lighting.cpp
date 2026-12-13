#include "scene.hpp"
#include "geometry.hpp"
#include "city_environment.hpp"
#include "view_bounds.hpp"

namespace relay {

using namespace scene_detail;

namespace {
constexpr std::uint64_t vehicleLightBase=5100000u;
}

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
    environment.contactShadows=false;
    const auto& graphics=renderer_.settings().effective;
    camera.farPlane=std::max(camera.farPlane,buildingViewDistance(graphics.viewDistance,options_.materialDetail>=3));
    const ViewBounds view(camera,aspect_);
    cityStreamGuard_=view.textureGuard(camera,aspect_,cityTextureReach);
    const auto light=applyCityEnvironment(environment,weather,graphics,world.sunset,options_.atmosphere,
        options_.clouds,options_.haze);
    const bool capturesReflectionViews=!renderer_.capabilities().nativeDirect3D12;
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
        shadowDistance,shadowReceiverLead,planarWater,race,alpha,std::clamp(dt,0.f,.1f)};
    environment.deltaSeconds=std::min(.1f,dt);
    environment.speedEffects=speedEffects;
    const float speedExposure=rf::mix(.20f,1.17f,smooth(3.f,73.f,roadSpeed));
    const float cameraExposure=rf::mix(1.f,.24f,smooth(0.f,.85f,inspect));
    const float boostExposure=1.f-.35f*rf::clamp(speedEffects.radialBlur);
    environment.motionBlurScale=graphics.motionBlur!=gfx::Quality::Off && graphics.motionBlurStrength>0.f?
        speedExposure*cameraExposure*boostExposure:0.f;
    renderer_.begin(camera,environment);
    primeCityView(camera);
    drawWorld(world,camera,environment.atmosphere.time,car,&outdoor);
    return {light.headlamps,light.beamScattering};
}

void Scene::drawPlayerLights(const VehicleArt& art,unsigned lod,const Mat4& pose,const VehicleLook& look,
                            const CityLighting& lighting) {
    const auto& damage=*look.damage;
    const float headlight=look.headlight;
    const auto aim=[&](V3 point,V3 deformed,V3 direction) {
        if (damage.scarCount) {
            const auto beam=art.deformedPoint(damage,point+direction*.16f)-deformed;
            if (rf::dot(beam,beam)>.001f) return rf::transformVector(pose,beam);
        }
        return rf::transformVector(pose,direction);
    };
    if (headlight>.04f) {
        const float flux=560.f*headlight*lighting.beamPower*(1.f-damage.engine*.61f);
        for (unsigned j=0;j<2 && flux>1.f;++j) {
            const float intact=art.lampOutput(damage,j,true,lod);
            if (intact<=0.f) continue;
            const auto& optic=art.lamp(VehicleLampKind::Head,j,lod);
            const auto point=optic.position;
            const auto deformed=art.deformedPoint(damage,point);
            const auto emitter=rf::transformPoint(pose,deformed);
            const auto direction=aim(point,deformed,{optic.normal.x*.07f+(j==0?-1.f:1.f)*(.021f+.11f*(1.f-intact)),
                -.052f-.15f*(1.f-intact),1.f});
            auto lamp=gfx::spotLightLumens(emitter,direction,flux*intact,66.f,.097f,.352f,art.headlightTint());
            lamp.shadowId=vehicleLightBase+j;
            lamp.sourceRadiusMetres=optic.radius();
            lamp.sourceSpan=rf::transformVector(pose,optic.span);
            lamp.sourceCrossSpan=rf::transformVector(pose,optic.crossSpan);
            lamp.contactShadowReach=0.f;
            lamp.fogScattering=lighting.beamScattering;
            lamp.lensFlare=1.6f*headlight*(1.f-damage.engine*.61f)*intact;
            renderer_.light(lamp);
        }
    }
    if (look.reverse) {
        for (const float side:{-1.f,1.f}) {
            const float intact=art.lampOutput(damage,side>0.f,false,lod);
            if (intact<=0.f) continue;
            const auto& optic=art.lamp(VehicleLampKind::Reverse,side>0.f,lod);
            const auto point=optic.position;
            const auto deformed=art.deformedPoint(damage,point);
            const auto emitter=rf::transformPoint(pose,deformed);
            const auto direction=aim(point,deformed,{side*.13f,-.31f,-1.f});
            auto lamp=gfx::spotLightLumens(emitter,direction,130.f*intact,9.f,.30f,.71f,{1.f,.98f,.90f,1.f});
            lamp.shadowId=vehicleLightBase+(side<0.f?2u:3u);
            lamp.sourceRadiusMetres=optic.radius();
            lamp.contactShadowReach=0.f;
            renderer_.light(lamp);
        }
    }
    if (!options_.localLights) return;
    const float brake=smooth(.045f,.90f,look.brake);
    for (unsigned side=0;side<2;++side) {
        const float strength=art.lampOutput(damage,side,false,lod);
        const float flux=(6.1f*headlight*(.28f+.72f*lighting.beamPower)+31.f*brake)*strength;
        if (flux<.15f) continue;
        const auto& optic=art.lamp(VehicleLampKind::Tail,side,lod);
        const auto lamp=art.deformedPoint(damage,optic.position);
        const auto direction=aim(optic.position,lamp,{optic.normal.x*.15f,-.41f,-1.f});
        auto tail=gfx::spotLightLumens(rf::transformPoint(pose,lamp),direction,flux,
            rf::mix(2.6f,4.7f,brake),.39f,1.08f,{1.f,.074f,.033f,1.f});
        tail.shadowId=vehicleLightBase+4u+side;
        tail.sourceRadiusMetres=optic.radius();
        tail.sourceSpan=rf::transformVector(pose,optic.span);
        tail.sourceCrossSpan=rf::transformVector(pose,optic.crossSpan);
        tail.contactShadowReach=0.f;
        tail.fogScattering=.06f;
        renderer_.light(tail);
    }
}

void Scene::drawPlayerIndicators(const VehicleArt& art,unsigned lod,const Mat4& pose,float distance,const VehicleLook& look) {
    if (!look.indicators || distance>=25.f) return;
    const auto& damage=*look.damage;
    constexpr Color amber{1.f,.34f,.038f,1.f};
    for (unsigned side=0;side<2;++side) {
        if (!(look.indicators&(1u<<side))) continue;
        for (const bool front:{true,false}) {
            const float intact=art.lampOutput(damage,side,front,lod);
            if (intact<=0.f) continue;
            const auto& optic=art.lamp(front?VehicleLampKind::FrontSignal:VehicleLampKind::RearSignal,side,lod);
            const auto position=rf::transformPoint(pose,art.deformedPoint(damage,optic.position));
            auto light=gfx::pointLightLumens(position,19.f*intact,3.8f,amber);
            light.shadowId=vehicleLightBase+6u+side+(front?0u:2u);
            light.sourceRadiusMetres=optic.radius();
            light.contactShadowReach=0.f;
            renderer_.light(light);
        }
    }
}

void Scene::drawNpcBeam(const VehicleArt& art,unsigned lod,const Mat4& pose,float distance,float headlight,
                       const Damage& damage,unsigned carIndex) {
    const float left=art.lampOutput(damage,0u,true,lod);
    const float right=art.lampOutput(damage,1u,true,lod);
    const float strength=left+right;
    const float fade=1.f-smooth(16.f,30.f,distance);
    const float lumens=228.f*strength*headlight*fade*(1.f-damage.engine*.61f);
    if (lumens<=1.f) return;

    const auto& leftLamp=art.lamp(VehicleLampKind::Head,0u,lod);
    const auto& rightLamp=art.lamp(VehicleLampKind::Head,1u,lod);
    const auto center=(leftLamp.position*left+rightLamp.position*right)*(1.f/strength);
    const auto position=rf::transformPoint(pose,art.deformedPoint(damage,center));
    const auto downRoad=rf::transformVector(pose,{0.f,-.082f,1.f});
    // Both lenses are already emissive. Only the nearby road receives a shared spill light.
    auto spill=gfx::spotLightLumens(position,downRoad,lumens,24.f,.14f,.43f,art.headlightTint());
    spill.shadowId=vehicleLightBase+std::uint64_t(carIndex)*12u;
    spill.contactShadowReach=0.f;
    spill.fogScattering=0.f;
    renderer_.light(spill);
}

void Scene::addNpcRearGlow(const NpcRearLights& rear,V3 eye,float night,float reach) {
    // Let the lens mesh carry the near view. Integrating a small emissive core
    // in the particle pass keeps the lamps legible after the body LOD is culled.
    const float relative=rear.distance/185.f;
    const float fade=smooth(7.f,52.f,rear.distance)*(1.f-smooth(reach*.74f,reach,rear.distance));
    const float emission=night*rear.visibility*fade/(1.f+relative*relative);
    if (emission<.003f) return;
    const auto& art=*rear.art;
    const auto& damage=*rear.damage;
    for (unsigned side=0;side<2;++side) {
        const float output=art.lampOutput(damage,side,false,rear.lod);
        if (output<=0.f) continue;
        const auto& lens=art.lamp(VehicleLampKind::Tail,side,rear.lod);
        const auto surface=rf::transformPoint(rear.pose,art.deformedPoint(damage,lens.position));
        const auto normal=rf::transformVector(rear.pose,lens.normal);
        const float facing=smooth(.08f,.51f,rf::dot(normal,rf::normalized(eye-surface)));
        const float strength=emission*output*facing;
        if (strength<.003f) continue;
        // The small offset places the core outside the lens depth on both render backends.
        const auto point=surface+normal*.072f;
        const float intensity=2.75f+3.90f*rear.brake;
        const float size=std::clamp(rf::length(lens.span)*.75f,.058f,.145f);
        lightSprites_.push_back({point,{}, {intensity,intensity*.057f,intensity*.026f,strength},
            size,0.f,0.f,.038f,0.f,gfx::ParticleStyle::Light,{}});
    }
}

void Scene::drawNpcRearReflection(const NpcRearLights& rear,float night,float wetness,float capacityFade) {
    const float flux=(8.0f+24.f*rear.brake)*night*wetness*rear.visibility*capacityFade;
    if (flux<.15f) return;
    const auto& art=*rear.art;
    const auto& damage=*rear.damage;
    for (unsigned side=0;side<2;++side) {
        const float output=art.lampOutput(damage,side,false,rear.lod);
        if (output*flux<.15f) continue;
        const auto& lens=art.lamp(VehicleLampKind::Tail,side,rear.lod);
        const auto surface=art.deformedPoint(damage,lens.position);
        const auto position=rf::transformPoint(rear.pose,surface+lens.normal*.035f);
        const auto direction=rf::transformVector(rear.pose,{lens.normal.x*.22f,-.37f,-1.f});
        // Use the wet roadway's own roughness and normal for the reflection. The
        // light follows the lens over crests without placing geometry on a bridge.
        auto spill=gfx::spotLightLumens(position,direction,flux*output,
            rf::mix(10.f,16.f,rear.brake),.31f,.88f,{1.f,.062f,.025f,1.f});
        spill.shadowId=vehicleLightBase+std::uint64_t(rear.index)*12u+4u+side;
        spill.sourceRadiusMetres=lens.radius();
        spill.sourceSpan=rf::transformVector(rear.pose,lens.span);
        spill.sourceCrossSpan=rf::transformVector(rear.pose,lens.crossSpan);
        spill.contactShadowReach=0.f;
        spill.fogScattering=0.f;
        renderer_.light(spill);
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
