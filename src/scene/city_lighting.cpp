#include "city/tunnels.hpp"
#include "scene.hpp"
#include "geometry.hpp"
#include "city_environment.hpp"
#include "view_bounds.hpp"
#include "street_lighting.hpp"
#include "driving_optics.hpp"
#include "vehicle_rear_optics.hpp"

namespace relay {

using namespace scene_detail;

namespace {

// Estimate the low-frequency light returned by the surrounding street. Use
// world position rather than the camera frustum so looking back cannot change
// the tint. Individual sources and their specular lobes stay in the light grid.
Color districtBounce(const WorldArt& world,const Race* race,V3 position,Color unlit,float power,float& lampEnergy) {
    constexpr float reach=94.f;
    float total=0.f;
    V3 energy{};
    world.lampVisibility.query([&](const rf::VisibilityBounds& bounds) {
        return lightBoundsDistanceSquared(position,bounds)<reach*reach;
    },[&](unsigned index,const rf::VisibilityBounds&) {
        const auto id=world.streetLights[index];
        const auto& lamp=world.lights[id];
        const float horizontal=lightDistanceSquared(position,lamp.position);
        if (horizontal>=reach*reach) return;
        const float height=lamp.position.y-position.y;
        if (height<=0.f || height>=19.f) return;
        if (race && id<world.roadsideLightOwners.size()) {
            const auto* prop=race->roadsideProp(world.roadsideLightOwners[id]);
            if (prop && prop->broken) return;
        }
        const float overlap=index<world.streetLightOverlapGain.size()?world.streetLightOverlapGain[index]:1.f;
        const float attenuation=1.f-horizontal/(reach*reach);
        // An overhead motorway head is only about 7.3 m above its own
        // pavement. An observer another storey down sees the soffit, not
        // the deck's bright road bounce.
        const bool motorway=lamp.spotPattern==gfx::SpotPattern::Roadway;
        const float level=smooth(0.f,3.8f,height)*(1.f-(motorway?
            smooth(8.7f,11.8f,height):smooth(10.f,19.f,height)));
        const float weight=attenuation*attenuation*overlap*level*std::clamp(lamp.intensity/930.f,0.f,1.8f);
        total+=weight;
        energy+=V3{lamp.color.r,lamp.color.g,lamp.color.b}*weight;
    });
    // Low storefront strips also return coloured light from the pavement.
    // Query a small world-space footprint, independent of the camera direction
    // and direct lamp budget. Overhead signs do not illuminate lower decks.
    if (power>0.f) world.fixtureVisibility.query([&](const rf::VisibilityBounds& bounds) {
        return bounds.distanceSquared(position)<28.f*28.f;
    },[&](unsigned index,const rf::VisibilityBounds&) {
        const auto id=world.fixtureLights[index];
        const auto& strip=world.lights[id];
        const auto c=strip.color;
        const float peak=std::max({c.r,c.g,c.b});
        const float chroma=peak-std::min({c.r,c.g,c.b});
        if (peak<=.01f || chroma<peak*.16f) return;
        const float h=strip.position.y-position.y;
        if (h<=0.f || h>=8.f) return;
        const float radius=std::clamp(strip.radius*2.35f,8.f,28.f);
        const float t=1.f-lightDistanceSquared(position,strip.position)/(radius*radius);
        if (t<=0.f) return;
        if (race && id<world.roadsideLightOwners.size()) {
            const auto* prop=race->roadsideProp(world.roadsideLightOwners[id]);
            if (prop && prop->broken) return;
        }
        const float weight=t*t*smooth(0.f,1.5f,h)*(1.f-smooth(5.f,8.f,h))*
            rf::clamp(strip.intensity/540.f)*rf::clamp(1.75f*chroma/peak);
        total+=weight;
        energy+=V3{c.r,c.g,c.b}*(1.6f*weight/peak);
    });
    lampEnergy=total;
    if (total<=.0001f || power<=0.f) return unlit;
    // The photometric lamp colors have unit luminance. Saturate the gain in
    // dense intersections rather than brightening each overlapping pool.
    const V3 tint=energy*(.094f/total);
    return blend(unlit,{tint.x,tint.y,tint.z,1.f},power*total/(total+3.4f));
}

// Pick up the penumbra at each side of the overhead span. A positive hit
// underneath the deck must never count when the car is driving on top.
float deckCover(const Highway& road,const HighwayContact& span,float receiverHeight) {
    const auto& section=road.sections()[span.section];
    const auto station=section.at(span.distance);
    const float side=span.offset>=0.f?1.f:-1.f;
    const float clearance=side*(section.edge(station,side)-span.offset);
    const float gap=span.height-receiverHeight;
    return smooth(1.7f,4.f,gap)*(1.f-smooth(13.f,34.f,gap))*smooth(0.f,2.4f,clearance);
}

// Project to the estimated deck plane, then correct for the elevation at
// that crossing. A ramp or second flyover can occupy a different height.
float solarCover(const Highway& road,V3 eye,V3 sunSlope,float gap) {
    const auto point=eye+sunSlope*gap;
    const auto blocker=road.contact({point.x,eye.y+34.f,point.z},0.f);
    if (!blocker) return 0.f;
    const auto projected=eye+sunSlope*(blocker->height-eye.y);
    const auto hit=road.contact(projected+V3{0,1.75f,0},0.f);
    if (!hit || hit->section!=blocker->section) return 0.f;
    return deckCover(road,*hit,eye.y);
}

} // namespace

float Scene::cityCameraSurface(V3 position) const {
    const auto& layout=cityLayout();
    float height=city_?city_->pavingGrid.elevation(layout,position):layout.elevation(position.x,position.z);
    if (city_) {
        if (const auto deck=city_->promenade.top(position.x,position.z)) height=std::max(height,deck->height);
    }
    if (const auto deck=layout.highway().contact(position,1.20f))
        height=layout.highway().sections()[deck->section].stadiumBranch()?deck->height:std::max(height,deck->height);
    if (height<CityLayout::waterLevel && layout.waterDistance(position.x,position.z)<0.f)
        height=CityLayout::waterLevel;
    return height;
}
Scene::CityLighting Scene::beginCityFrame(const gfx::Camera& camera,const ViewBounds& view,
                                          const WeatherFrame& weather,V3 car,float roadSpeed,
                                          float inspect,float dt,const gfx::SpeedEffects& speedEffects,
                                          const Race* race,float alpha,bool preloadView) {
    cityStreamEye_=camera.position;
    cityStreamAhead_=camera.position+camera.direction*55.f;
    auto& world=*city_;
    auto environment=world.environment;
    environment.useReflectionGeometry=true;
    const auto& graphics=renderer_.settings().effective;
    environment.contactShadows=graphics.shadows>=gfx::Quality::High && options_.localLights>=2u;
    cityStreamGuard_=view.textureGuard(camera,aspect_,buildingTextureReach);
    const auto submitWorld=[&](const OutdoorLight& outdoor) {
        const bool lit=renderer_.inspectionStage()>=gfx::InspectionStage::Lighting;
        if (lit) {
            const float covered=tunnels::enclosure(cityLayout(),camera.position);
            environment.sunIntensity*=1.f-.96f*covered;
            environment.ambientIntensity*=1.f-.42f*covered;
        }
        renderer_.begin(camera,environment);
        primeCityView(view);
        drawWorld(world,camera,view,environment.atmosphere.time,car,&outdoor);
        if (race) drawParkedCars(race->parkedTraffic(),view,weather.wetness);
    };
    if (renderer_.inspectionStage()<gfx::InspectionStage::Lighting) {
        environment.atmosphere.time=float(weather.seconds);
        environment.deltaSeconds=std::min(.1f,dt);
        submitWorld({weather,0.f,0.f,weather.sunDirection(),0.f,0.f,false,race,alpha,
            std::clamp(dt,0.f,.1f),preloadView});
        return {};
    }
    // Use the requested lighting tier, independent of backend feature
    // reductions and of the player's cloud, post-processing and fog switches.
    const bool refined=options_.renderer.illuminationQuality==gfx::Quality::Ultra && options_.materialDetail>=3u;
    const auto light=applyCityEnvironment(environment,weather,graphics,world.sunset,options_.atmosphere,
        options_.clouds,options_.haze,refined,camera.position);
    const auto& layout=cityLayout();
    const float urban=layout.urbanDensity(car);
    const V3 toCentre{680.f-camera.position.x,0.f,480.f-camera.position.z};
    const float night=1.f-smooth(-.21f,-.025f,environment.sunDirection.y);
    // Let pavement radiance return softly onto walls and undersides using the
    // existing hemisphere term. Wet pavement absorbs more diffuse fill.
    const float pavementBounce=light.streetLamps*rf::mix(.26f,.73f,urban)*
        rf::mix(1.f,.62f,weather.wetness);
    // On wet asphalt the cool return from sky and windows remains
    // discernible between the warm pools of direct roadway light.
    const auto diffuseStreet=blend({.103f,.080f,.066f,1.f},{.048f,.072f,.096f,1.f},
        night*weather.wetness);
    environment.groundColor=blend(environment.groundColor,diffuseStreet,pavementBounce);
    float lampEnergy=0.f;
    if ((refined || night>0.f) && light.streetLamps>0.f) {
        const auto strength=light.streetLamps*rf::mix(.79f,.52f,weather.wetness);
        environment.groundColor=districtBounce(world,race,car,environment.groundColor,refined?strength:0.f,lampEnergy);
    }
    const float port=1.f-smooth(24.f,128.f,layout.waterDistance(car.x,car.z));
    environment.groundColor=blend(environment.groundColor,{.024f,.055f,.066f,1.f},night*port*.56f);
    applySkyPollution(environment,weather,urban,lampEnergy*light.streetLamps,toCentre,port);
    if (graphics.textureQuality==gfx::TextureQuality::Lowest &&
        graphics.globalIllumination==gfx::GlobalIllumination::Off) {
        // Indirect sky and pavement bounce without probes or a second pass.
        // Leave the sky background, sunlight, lamp emission and UI unchanged.
        environment.groundColor=blend(environment.groundColor,environment.skyColor,.21f);
        environment.ambientIntensity*=rf::mix(1.12f,1.56f,night);
    }
    // Average the aperture around the windscreen, including the direction of
    // travel. Only metering changes here. Geometry retains its local lighting.
    if (graphics.autoExposure) {
        const auto axis=V3{camera.direction.x,0.f,camera.direction.z};
        const auto right=V3{axis.z,0.f,-axis.x};
        float cover=0.f;
        const float direct=refined?smooth(.14f,.38f,environment.sunDirection.y)*
            smooth(.06f,1.6f,environment.sunIntensity):0.f;
        const auto sunSlope=environment.sunDirection/std::max(.14f,environment.sunDirection.y);
        for (int j=-1;j<=1;++j) for (int i=-1;i<=1;++i) {
            const auto eye=car+axis*(3.25f+float(j)*6.f)+right*(float(i)*3.2f);
            const auto span=layout.highway().contact(eye+V3{0,34.f,0},0.f);
            if (refined) {
                // At a low solar angle only meter the stable sky aperture.
                const auto& highway=layout.highway();
                const float sky=span?deckCover(highway,*span,eye.y):0.f;
                const float gap=span && span->height>eye.y+2.f?span->height-eye.y:8.f;
                const float shaded=direct>0.f?solarCover(highway,eye,sunSlope,gap):0.f;
                const float weight=(i==0?.50f:.25f)*(j==0?.50f:.25f);
                cover+=weight*rf::mix(sky,shaded,.42f*direct);
                continue;
            }
            if (!span) continue;
            const float gap=span->height-eye.y;
            cover+=smooth(1.7f,4.f,gap)*(1.f-smooth(13.f,34.f,gap))*
                (i==0?.50f:.25f)*(j==0?.50f:.25f);
        }
        environment.exposureKey*=1.f+(refined?rf::mix(.185f,.095f,night):rf::mix(.13f,.069f,night))*cover;
    }
    const auto& caps=renderer_.capabilities();
    const bool capturesReflectionViews=!caps.nativeDirect3D12 && !caps.nativeDirect3D11;
    bool planarWater=false;
    // Cover the complete reflection fade range, even with sun shadows disabled.
    if (graphics.reflections>=gfx::Quality::Medium &&
        streetReflections(options_,graphics)==StreetReflections::Hybrid &&
        layout.waterDistance(camera.position.x,camera.position.z)<185.f) {
        // The extra margin preserves the reflection through wave displacement and camera jitter.
        planarWater=std::ranges::any_of(world.planarWaterBatches,[&](unsigned index) {
            const auto& water=world.batches[index];
            return view.sees(water.center,water.halfExtent,graphics.viewDistance,1.25f);
        });
    }
    if (planarWater && (capturesReflectionViews || caps.nativeDirect3D12)) environment.reflectionPlaneHeight=CityLayout::waterLevel;
    // Both backends bound their sun maps even when the horizon extends much farther.
    const float shadowDistance=environment.sunIntensity>(capturesReflectionViews?0.f:.005f)?
        std::min(environment.shadowDistance,250.f):0.f;
    const float shadowReceiverLead=std::min(26.f,std::abs(roadSpeed)*.30f);
    const OutdoorLight outdoor{weather,light.fixtures,light.streetLamps,environment.sunDirection,
        shadowDistance,shadowReceiverLead,planarWater,race,alpha,std::clamp(dt,0.f,.1f),preloadView};
    environment.deltaSeconds=std::min(.1f,dt);
    environment.speedEffects=speedEffects;
    const float speedExposure=rf::mix(.16f,1.35f,smooth(4.f,53.f,std::abs(roadSpeed)));
    const float cameraExposure=rf::mix(1.f,.24f,smooth(0.f,.85f,inspect));
    environment.motionBlurScale=graphics.motionBlur!=gfx::Quality::Off && graphics.motionBlurStrength>0.f?
        speedExposure*cameraExposure*drivingShutterGain(speedEffects.travel,speedEffects.radialBlur):0.f;
    submitWorld(outdoor);
    const float roadFilm=streetReflections(options_,graphics)==StreetReflections::Off?
        0.f:smooth(.24f,.83f,weather.wetness);
    return {light.headlamps,light.beamScattering,1.f-smooth(-.10f,.055f,environment.sunDirection.y),roadFilm};
}

void Scene::drawTurnLights(const VehicleArt& art,unsigned lod,const Mat4& pose,const VehicleLook& look,
                          V3 eye,float distance,unsigned carIndex) {
    if (!look.indicators || distance>=108.f) return;
    const bool authored=art.hasAuthoredLights();
    if (authored && !look.npc) return;
    const bool halos=look.drawInCamera && renderer_.inspectionStage()>=gfx::InspectionStage::Effects;
    if (look.npc && (!halos && (authored || distance>=23.f))) return;
    const auto& damage=*look.damage;
    constexpr Color amber{1.f,.34f,.038f,1.f};
    for (unsigned side=0;side<2;++side) {
        if (!(look.indicators&(1u<<side))) continue;
        for (const bool front:{true,false}) {
            const float intact=art.lampOutput(damage,side,front,lod);
            if (intact<=0.f) continue;
            const auto kind=front?VehicleLampKind::FrontSignal:VehicleLampKind::RearSignal;
            const auto& optic=art.lamp(kind,side,lod);
            const auto position=rf::transformPoint(pose,art.deformedPoint(damage,optic.position));
            const auto normal=rf::normalized(rf::transformVector(pose,optic.normal));
            const float strength=intact*(look.npc?look.indicatorVisibility:1.f);
            if (strength<=0.f) continue;
            if (halos) {
                const float facing=rf::dot(normal,rf::normalized(eye-position));
                if (look.npc) {
                    const auto halo=npcTurnHalo(optic.radius(),facing,distance,strength);
                    if (halo.alpha>.004f) {
                        const auto tint=authored?art.indicatorTint(kind,side,look.indicators):
                            Color{1.f,.31f,.018f,1.f};
                        const auto glow=[&](float radius,float power,float alpha) {
                            sceneSprites_.push_back({position+normal*.072f,{},
                                {power*tint.r,power*tint.g,power*tint.b,alpha},
                                radius,0.f,0.f,.063f,0.f,gfx::ParticleStyle::Light,{}});
                        };
                        if (std::max({tint.r,tint.g,tint.b})>0.f) {
                            glow(halo.spread,2.6f,.23f*halo.alpha);
                            glow(halo.core,5.6f,halo.alpha);
                        }
                    }
                } else {
                    const float visible=smooth(.03f,.56f,facing)*smooth(12.f,38.f,distance)*
                        (1.f-smooth(88.f,108.f,distance))*intact;
                    if (visible>.004f) sceneSprites_.push_back({position+normal*.072f,{}, {4.1f,1.30f,.07f,visible},
                        std::max(.063f,optic.radius()*.88f),0.f,0.f,.063f,0.f,gfx::ParticleStyle::Light,{}});
                }
            }
            // Authored KHR rigs submit their physical light once in driving_view.
            if (authored || distance>=23.f) continue;
            const float lumens=look.npc?29.f*(1.f-smooth(18.f,23.f,distance)):19.f;
            auto light=gfx::pointLightLumens(position,lumens*strength,look.npc?4.2f:3.8f,amber);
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
