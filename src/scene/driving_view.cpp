#include "scene.hpp"
#include "career_profile.hpp"
#include "view_bounds.hpp"
#include "driving_optics.hpp"
#include "traffic_window.hpp"
#include "minimal_rain.hpp"
#include "street_ink.hpp"
#include "manhole_steam.hpp"
#include "draw_helpers.hpp"
#include "vehicle_contacts.hpp"
#include "vehicle_headlighting.hpp"
#include "vehicle_rear_optics.hpp"

#include <algorithm>
#include <chrono>

namespace relay {

using namespace scene_detail;

namespace {
std::array<float,4> vehicleScreenBounds(const ViewBounds& view,const Mat4& pose,const CarSpec& car,float nearPlane) {
    float left=1.f,right=0.f,bottom=1.f,top=0.f;
    for (const float x:{-car.width*.58f-.06f,car.width*.58f+.06f})
        for (const float y:{-car.ride-.14f,car.height-car.ride+.29f})
            for (const float z:{-car.length*.51f-car.massCenter()-.13f,car.length*.51f-car.massCenter()+.13f}) {
                const V3 delta=rf::transformPoint(pose,{x,y,z})-view.origin;
                const float depth=rf::dot(view.forward,delta);
                if (depth<=nearPlane) continue;
                const float u=rf::clamp(.5f+.5f*rf::dot(view.right,delta)/(depth*view.horizontal));
                const float v=rf::clamp(.5f+.5f*rf::dot(view.up,delta)/(depth*view.vertical));
                left=std::min(left,u);
                right=std::max(right,u);
                bottom=std::min(bottom,v);
                top=std::max(top,v);
            }
    if (left>=right || bottom>=top) return {};
    return {(right+left)*.5f,(top+bottom)*.5f,(right-left)*.83f+.018f,(top-bottom)*.83f+.024f};
}
}

gfx::Camera Scene::race(const Race& race,RaceEffects& vfx,CameraView view,float alpha,float dt,const OrbitInput& orbitInput,
                        const gfx::Camera* filmCamera,bool frontView,const Navigation* navigation,
                        std::optional<CareerCharacter> character,bool preloadView,bool adaptDetail) {
    const auto& player=race.racers.front().vehicle;
    auto& playerArt=vehicleArt(player.model);
    const auto& graphics=renderer_.settings().effective;
    using Timer=std::chrono::steady_clock;
    const auto trafficStart=graphics.gpuProfiling?Timer::now():Timer::time_point{};
    streamTraffic();
    const double trafficServiceMs=graphics.gpuProfiling?
        std::chrono::duration<double,std::milli>(Timer::now()-trafficStart).count():0.;
    const bool exploring=race.openWorld()!=nullptr;
    const auto body=player.pose(alpha);
    const V3 car=rf::transformPoint(body,{});
    const V3 physicalForward=rf::transformVector(body,{0,0,1});
    const V3 planarVelocity{player.state.velocity.x,0.f,player.state.velocity.z};
    const float planarSpeed=rf::length(planarVelocity);
    V3 ahead=rf::normalized({physicalForward.x,0,physicalForward.z});
    if (rf::length(ahead)<.5f)
        ahead=exploring?map_.recoveryPoint(car).second:race.track.at(race.racers.front().progress.projection.s).tangent;
    frontView=frontView && !filmCamera;
    if (frontView_!=frontView) {
        frontView_=frontView;
        resetCameraTracking();
    }
    const bool cabinView=!filmCamera && !frontView && view==CameraView::Cockpit;
    const bool cabinOrbit=cabinView && orbitInput.dragging;
    if (cockpitOrbit_!=cabinOrbit) {
        cockpitOrbit_=cabinOrbit;
        orbit_={};
        resetCameraTracking();
    }
    const bool cockpit=cabinView && !cabinOrbit;
    if (!frontView && !cockpit)
        orbit_.update(orbitInput,planarSpeed,dt);
    const float inspect=frontView || cockpit?0.f:orbit_.amount();
    const V3 up=rf::transformVector(body,{0,1,0});
    const bool hood=!frontView && view==CameraView::Hood && up.y>.43f;
    const bool bumper=!frontView && view==CameraView::Bumper && up.y>.43f;
    const bool close=view==CameraView::Close;
    const bool far=view==CameraView::FarChase;
    const bool chase=!frontView && !filmCamera && !cabinView && !hood && !bumper;
    V3 follow=ahead;
    if (chase) {
        constexpr float turn=2.f*rf::pi;
        const float carYaw=std::atan2(ahead.x,ahead.z);
        float heading=carYaw;
        if (planarSpeed>.65f) {
            const float velocityYaw=std::atan2(planarVelocity.x,planarVelocity.z);
            // Use the travel direction once the car is moving, with a stable
            // return to its nose direction as it comes to a stop.
            heading=carYaw+std::remainder(velocityYaw-carYaw,turn)*smooth(.65f,3.8f,planarSpeed);
        }
        followYaw_=cut_?heading:advanceChaseYaw(followYaw_,heading,dt);
        follow=rf::forward(followYaw_+orbitInput.chaseYaw,0.f);
    }

    const auto& spec=player.spec();
    followSpeed_=cut_?planarSpeed:rf::mix(followSpeed_,planarSpeed,rf::dampingWeight(6.f,dt));
    const float stretch=rf::clamp(followSpeed_/62.f);
    const bool drivingCamera=!filmCamera && !frontView && !race.finished();
    const bool travelView=drivingCamera && !preloadView && !cabinOrbit;
    // Account for steady camera travel in the spark shutter, excluding
    // camera cuts, orbit moves and the independent cinematic camera.
    const V3 sparkTracking=travelView && !cut_ && dt>0.f && inspect<.035f?planarVelocity:V3{};
    const auto layer=renderer_.inspectionStage();
    const bool lightsEnabled=layer>=gfx::InspectionStage::Lighting;
    const bool fxEnabled=layer>=gfx::InspectionStage::Effects;
    // DX11 has a protected radial resolve but no velocity buffer. Respect
    // the requested switch on that path. The radial pass masks the subject.
    const bool radialOnly=renderer_.capabilities().nativeDirect3D11 && graphics.motionBlur==gfx::Quality::Off;
    const auto& optics=radialOnly?renderer_.settings().requested:graphics;
    const float blurStrength=optics.motionBlur!=gfx::Quality::Off?optics.motionBlurStrength:0.f;
    const float travelBlur=shutterTravel(followSpeed_,blurStrength,inspect,travelView);
    const float zoom=travelView?roadZoom(followSpeed_)*(1.f-inspect):0.f;
    // Leave room to see the rear wheels on launch, then lock the chase gap.
    // Moving the eye backwards while closing the lens cancels magnification.
    const float rolling=smooth(0.f,16.f,followSpeed_);
    const float followDistance=(close?4.63f:far?9.35f:5.88f)+rolling*(far?1.06f:.72f);
    const float followHeight=(close?1.27f:far?2.82f:1.62f)+rolling*.14f;
    const V3 bumperAnchor=car+up*(std::clamp(spec.height*.31f,.34f,.53f)-spec.ride);
    V3 desired=car+follow*(frontView?followDistance:-followDistance)+V3{0,followHeight,0};
    V3 focus=car+follow*((close?4.2f:far?5.85f:5.05f)+stretch*2.05f)+V3{0,close?.16f:.19f,0};
    if (hood) {
        desired=car+physicalForward*(spec.length*.26f)+up*.48f;
        focus=car+physicalForward*19.f+up*.35f;
    } else if (bumper) {
        desired=bumperAnchor+physicalForward*(spec.length*.5f-spec.massCenter()+.12f);
        focus=desired+physicalForward*25.f;
    }
    if (frontView) {
        focus=car-ahead*spec.massCenter()+V3{0,.26f,0};
    } else if (cockpit) {
        desired=rf::transformPoint(body,playerArt.driverEye());
        const auto driverForward=rf::normalized(physicalForward-up*.10f);
        const auto look=std::abs(driverForward.y)>.96f?rf::normalized(driverForward+ahead*.43f):driverForward;
        focus=desired+look*21.f;
    } else if (inspect>0.f) {
        const V3 pivot=car+up*(spec.height*.53f-spec.ride)-physicalForward*spec.massCenter();
        const float radius=spec.length*(close?1.02f:1.16f)+(far?5.85f:3.55f)+stretch*1.12f;
        const float pitch=std::clamp(.43f+orbit_.pitch(),-.40f,1.06f);
        const V3 away=rf::rotate(ahead*-1.f,orbit_.yaw());
        const V3 eye=pivot+away*(radius*std::cos(pitch))+V3{0,radius*std::sin(pitch),0};
        desired=rf::mix(desired,eye,inspect);
        focus=rf::mix(focus,pivot,inspect);
    }
    const bool hoodOnly=hood && inspect<.035f;
    const bool bumperOnly=bumper && inspect<.035f;
    const bool mountedView=hoodOnly || bumperOnly || cockpit;
    const float rate=hoodOnly?24.f:rf::mix(10.5f,22.f,inspect);
    const V3 travel=car-cameraAnchor_;
    if (cockpit || bumperOnly || cut_ || rf::distance(desired,cameraPosition_)>34.f) {
        cameraPosition_=desired;
        cameraTarget_=focus;
        cut_=false;
    } else {
        // Carry steady road travel forward and damp changes in the follow offset and aim.
        const V3 advance{travel.x,0,travel.z};
        cameraPosition_=rf::mix(cameraPosition_+advance,desired,rf::dampingWeight(rate,dt));
        cameraTarget_=rf::mix(cameraTarget_+advance,focus,rf::dampingWeight(rate*.86f,dt));
        if (chase && inspect==0.f) {
            // Heading is already damped. Rotate the chase around the car
            // rather than lerping through it when the travel direction reverses.
            cameraPosition_={desired.x,cameraPosition_.y,desired.z};
            cameraTarget_={focus.x,cameraTarget_.y,focus.z};
        }
    }
    cameraAnchor_=car;
    V3 eye=cameraPosition_;
    const bool boostCamera=travelView && player.hasNitrous() && !player.disabled();
    if (boostCamera) {
        const float step=std::clamp(dt,0.f,.10f);
        const float flow=rf::clamp(player.nitrousFlow);
        // Brief ignition cuts between gears should not pump the lens.
        const float release=player.shiftTimer>0.f && player.overdrive>.1f?1.2f:5.5f;
        nitrousView_=rf::mix(nitrousView_,flow,rf::dampingWeight(flow>nitrousView_?13.f:release,step));
        nitrousLag_=minimalPreset_?0.f:rf::mix(nitrousLag_,flow,rf::dampingWeight(4.5f,step));
    } else {
        nitrousView_=nitrousLag_=0.f;
    }
    const float boost=nitrousView_*(1.f-inspect);
    const float viewFov=bumper?8.f:hood?7.f:far?3.f:close?-2.f:0.f;
    const float lensFov=cockpit?std::clamp(options_.fieldOfView+2.f,53.f,68.f):
        options_.fieldOfView+rf::mix(viewFov,-5.f,inspect);
    const float fov=minimalPreset_?
        minimalBoostFov(travelFov(lensFov,zoom,mountedView),mountedView,zoom,boost):
        travelFov(lensFov,zoom,mountedView,boost);
    if (bumperOnly) {
        // The lens can extend ahead of the collision hull. Pull it inside
        // the bumper when a wall or another body is in the way.
        const auto hit=race.world().sweepSphere(bumperAnchor,eye,.075f,{player.body,false});
        if (hit) eye=rf::mix(bumperAnchor,eye,std::max(0.f,hit->fraction-.035f));
        cameraClearance_=1.f;
    } else if (!mountedView) {
        auto pivot=car+V3{0,1.0f,0};
        pivot.y=std::max(pivot.y,cityCameraSurface(pivot)+.38f);
        for (float portion:{.48f,.72f,1.f}) {
            const V3 point=rf::mix(pivot,eye,portion);
            const float road=cityCameraSurface(point);
            eye.y+=std::max(0.f,(road+.38f-point.y)/portion);
        }
        const auto clearFraction=[&](V3 candidate) {
            const float length=rf::distance(pivot,candidate);
            const auto hit=race.world().sweepSphere(pivot,candidate,.36f,{player.body,false});
            return hit?std::max(0.f,hit->fraction-.11f/std::max(.11f,length)):1.f;
        };
        const float clear=clearFraction(eye);
        cameraClearance_=std::min(clear,rf::mix(cameraClearance_,clear,rf::dampingWeight(6.6f,dt)));
        eye=rf::mix(pivot,eye,cameraClearance_);
    } else {
        cameraClearance_=1.f;
    }
    float rumble=0.f;
    for (const auto& wheel:player.wheels) rumble+=wheel.rutRumble*.25f;
    if ((player.impactFlash>.04f || rumble>.041f || player.bottoming>.01f) && !mountedView && cameraClearance_>.94f) {
        const float noise=std::sin(race.elapsed()*82.f)*(player.impactFlash+rumble*.41f+player.bottoming*.32f);
        eye.y+=noise*rf::mix(.024f,.014f,zoom);
    }
    eye.y=std::max(eye.y,cityCameraSurface(eye)+(mountedView?.12f:.38f));
    const float nearPlane=cockpit?.034f:bumperOnly?.048f:hoodOnly?.065f:.12f;
    auto direction=rf::normalized(cameraTarget_-eye);
    if (chase && inspect<.035f) {
        // The obstruction sweep can bring the camera close to the car. Reserve
        // a margin below both rear corners using the final lens position.
        const auto upCamera=rf::normalized(rf::cross(direction,rf::cross(V3{0,1,0},direction)));
        const float lowerAngle=-std::atan(.86f*std::tan(fov*rf::pi/360.f));
        float pitch=0.f;
        for (const float side:{-1.f,1.f}) {
            const auto corner=rf::transformPoint(body,{side*spec.width*.50f,-spec.ride-.025f,
                -spec.length*.51f-spec.massCenter()})-eye;
            const float depth=rf::dot(corner,direction);
            if (depth>nearPlane)
                pitch=std::min(pitch,std::atan2(rf::dot(corner,upCamera),depth)-lowerAngle);
        }
        pitch=std::max(pitch,-.60f);
        if (pitch<0.f) direction=direction*std::cos(pitch)+upCamera*std::sin(pitch);
    }
    gfx::Camera camera{eye,direction,fov,nearPlane,std::nullopt};
    if (filmCamera) {
        camera=*filmCamera;
        camera.position.y=std::max(camera.position.y,cityCameraSurface(camera.position)+.38f);
        eye=camera.position;
    }
    // Resolve the skyline range before constructing the one driving view.
    const auto range=std::max(cityMinimumViewDistance,renderer_.settings().effective.viewDistance);
    camera.farPlane=std::max({streetLampVisibility,ridgeViewDistance,buildingViewDistance(range,options_.materialDetail>=3)});
    const auto focusPoint=frontView?focus:car+up*.48f;
    const Shot shot=cockpit?Shot::Cockpit:inspect>.42f?Shot::Orbit:mountedView?Shot::Hood:close?Shot::Close:Shot::Chase;
    const float focusDepth=cockpit?rf::mix(24.f,44.f,stretch):mountedView?rf::mix(27.f,48.f,stretch):
        rf::dot(focusPoint-camera.position,camera.direction);
    applyLens(camera,shot,dt,focusDepth);
    const ViewBounds viewBounds(camera,aspect_);
    const VehicleStructureView vehicleStructures(camera,aspect_);
    auto& world=*city_;
    const auto& weather=race.weather();
    const auto rainExposure=[&](V3 center) { return world.rainCover.blocks(center)?0.f:1.f; };
    if (layer>=gfx::InspectionStage::Grade && !filmCamera) {
        const auto& windshield=playerArt.windshieldCorners();
        if (!preloadView) {
            // The chase camera can already be in the open while the glass
            // remains under a span, or vice versa. Test the actual car.
            V3 glass=car;
            if (windshield) {
                const auto& corners=*windshield;
                glass=rf::transformPoint(body,(corners[0]+corners[1]+corners[2]+corners[3])*.25f);
            }
            const float incident=weather.rain>.001f?weather.rain*rainExposure(glass):0.f;
            windshieldWeather_.advance(incident,planarSpeed,dt);
        }
        if (drivingCamera && cockpit && windshield && !player.damage.missing(CrashPart::Windshield))
            camera.windshield=projectGlassRain(windshieldWeather_,viewBounds,*windshield,body,camera.nearPlane,
                                               weather.wind-planarVelocity);
    }
    gfx::SpeedEffects speedEffects;
    // Widen the existing exposure during injection. Never draw coloured streaks.
    if (layer==gfx::InspectionStage::Full && travelView && !minimalPreset_ && (boost>.001f || travelBlur>.001f)) {
        if (boost>.001f) {
            const float onset=std::max(0.f,nitrousView_-nitrousLag_)*(1.f-inspect);
            speedEffects.radialBlur=boostShutter(blurStrength,boost,zoom,onset);
            speedEffects.vignette=boost*(.07f+.055f*zoom);
        }
        // Combine edge-weighted exposure with velocity blur without
        // exceeding the shutter limit when nitrous is already active.
        const float perimeter=roadShutter(travelBlur,radialOnly);
        speedEffects.radialBlur+=perimeter*(1.f-speedEffects.radialBlur);
        if (!radialOnly) speedEffects.travel=std::min(1.f,1.27f*travelBlur);
        if (cockpit) speedEffects.subject={.50f,.045f,.64f,.34f};
        else if (hoodOnly) speedEffects.subject={.50f,.021f,.43f,.27f};
        else if (!bumperOnly) speedEffects.subject=vehicleScreenBounds(viewBounds,body,spec,camera.nearPlane);
    }
    if (!filmCamera && !preloadView) forecastRoadAhead(car,player.state.velocity,dt,navigation);
    else roadReadAhead_={};
    const auto& lastFrame=renderer_.statistics();
    runtimeBudget_.sample(lastFrame,dt,adaptDetail && !preloadView && !filmCamera && layer==gfx::InspectionStage::Full);
    const unsigned renderHeight=lastFrame.renderHeight;
    // Read the previous frame before beginCityFrame resets its counters.
    float ventCapacity=0.f;
    if (fxEnabled && options_.particles && options_.decals && !preloadView && !world.manholeVents.empty())
        ventCapacity=steamBudget_.sample(lastFrame,dt,graphics.gpuTargetHz);
    else steamBudget_.reset();
    const float pixelsAtOneMetre=float(renderHeight?renderHeight:720u)/(2.f*viewBounds.vertical);
    const auto lighting=beginCityFrame(camera,viewBounds,weather,car,planarSpeed,inspect,dt,speedEffects,&race,alpha,preloadView);
    // beginCityFrame clears statistics from the previous frame.
    cityStreamingStats_.trafficServiceMs=trafficServiceMs;
    if (ventCapacity>0.f && lighting.night>.7f)
        appendManholeSteam(sceneSprites_,viewBounds,world,weather.wind,weather.seconds,
            ventCapacity*smooth(.7f,1.f,lighting.night),options_.particles);
    if (nonPlayerActorsEnabled && !filmCamera) drawPedestrians(world,viewBounds,weather);
    if (exploring && !filmCamera) {
        for (const auto& event:map_.events()) {
            const float distance=rf::flatDistance(event.position,car);
            if (distance>172.f || !viewBounds.sees(event.position,{6,7,6},175.f,4.f)) continue;
            const auto color=trackInfo(event.venue).accent;
            const auto index=unsigned(event.venue);
            const float pulse=.91f+.09f*std::sin(float(weather.seconds)*3.1f+float(index));
            const uint64_t id=11100u+index*32u;
            gfx::Material core{color};
            core.castShadow=core.castLocalShadow=core.receiveShadow=false;
            core.doubleSided=true;
            core.roughness=.32f;
            core.emissive=colored(color,4.7f*pulse);
            auto halo=core;
            halo.alphaMode=gfx::AlphaMode::Additive;
            halo.albedo={0,0,0,1};
            halo.temporalReactive=true;
            halo.emissive=colored(color,1.66f*pulse);
            const bool destination=navigation && navigation->target() && navigation->target()->event==event.venue;
            const float near=destination?1.f:1.f-smooth(24.f,51.f,distance);
            if (near<.998f) {
                // Compact chequered route sign. It faces the camera on a cross street.
                const float extent=(1.f-near)*(.92f+.012f*distance);
                const auto center=event.position+V3{0,4.54f,0};
                const auto toCamera=camera.position-center;
                const float face=std::atan2(toCamera.x,toCamera.z);
                const auto axis=rf::rotate({1,0,0},face);
                auto badge=core;
                badge.temporalReactive=true;
                badge.emissive=colored(color,pulse*(1.9f+.8f*(1.f-smooth(139.f,172.f,distance))));
                for (unsigned k=0;k<6u;++k) {
                    const float x=float(k%3u)-1.f,y=float(k/3u)-.5f;
                    const auto cell=center+axis*(x*extent*.297f)+V3{0,(y*.289f+.083f*x)*extent,0};
                    auto ink=badge;
                    if ((k&1u)!=0u) {
                        ink.albedo={.04f,.063f,.08f,1};
                        ink.emissive=colored(color,.076f);
                    }
                    submit(renderer_,markerMesh_,ink,objectBasis(cell,face)*
                        rf::compose({}, {},{extent*.291f,extent*.286f,.042f}),id+16u+k,false);
                }
            }
            if (near<.002f) continue;
            core.emissive=colored(color,pulse*(1.f+near*1.76f));
            halo.emissive=colored(color,pulse*.89f*near);
            if (near<.998f) { core.alphaMode=gfx::AlphaMode::Blend; core.albedo.a=near; core.temporalReactive=true; }
            submit(renderer_,eventMarkers_[index].ring,core,Mat4::identity(),id,false);
            submit(renderer_,eventMarkers_[index].halo,halo,Mat4::identity(),id+1,false);

            const auto right=rf::normalized(rf::cross({0,1,0},event.forward));
            const auto yaw=std::atan2(event.forward.x,event.forward.z);
            const float y=event.position.y+4.62f;
            const auto bar=[&](V3 position,V3 scale,uint64_t part) {
                submit(renderer_,markerMesh_,core,objectBasis(position,yaw)*rf::compose({}, {},scale),id+part,false);
            };
            for (float side:{-1.f,1.f}) {
                auto p=event.position+right*(side*5.25f);
                p.y=cityCameraSurface(p);
                const float height=y-p.y;
                const uint64_t first=side<0.f?2u:5u;
                bar(p+V3{0,height*.50f,0},{.153f,height,.153f},first);
                bar(p+V3{0,height*.63f,0}-right*(side*.27f),{.068f,height*.56f,.071f},first+1);
                bar({p.x,y-.20f,p.z},{.51f,.51f,.26f},first+2);
            }
            const V3 top{event.position.x,y,event.position.z};
            // Leave a clear central window over an approaching road.
            bar(top,{1.78f,.103f,.116f},8);
            for (unsigned cell=0;cell<7;++cell) {
                const auto p=top+right*(float(int(cell)-3)*.255f);
                const float row=cell%2u?.23f:-.23f;
                bar(p+V3{0,row,0},{.225f,.221f,.12f},9u+cell);
            }
        }
    }
    if (race.freeDrive() && !filmCamera) {
        constexpr Color aqua{.081f,.86f,.72f,1};
        const auto& sites=cityLayout().fuelSites();
        for (unsigned i=0;i<sites.size();++i) {
            const auto& site=sites[i];
            if (site.name.empty() || rf::flatDistance(site.forecourt,car)>122.f) continue;
            for (unsigned pump=0;pump<FuelSite::pumpCount;++pump) {
                const auto bay=site.bay(pump);
                if (!viewBounds.sees(bay,{2.1f,.22f,2.1f},125.f,1.f)) continue;
                const float pulse=.92f+.08f*std::sin(race.weather().seconds*3.9f+float(pump)*.6f);
                const bool selected=site.parked(player.state.position,pump);
                gfx::Material core{aqua};
                core.castShadow=core.receiveShadow=false;
                core.doubleSided=true;
                core.emissive=colored(aqua,pulse*(selected?3.5f:2.43f));
                auto halo=core;
                halo.albedo={.014f,.063f,.057f,1};
                halo.alphaMode=gfx::AlphaMode::Additive;
                halo.temporalReactive=true;
                halo.emissive=colored(aqua,pulse*(selected?1.61f:.95f));
                const auto id=10900u+i*16u+pump*2u;
                submit(renderer_,fuelPad_,core,rf::compose(bay+V3{0,.054f,0}),id,false);
                submit(renderer_,fuelHalo_,halo,rf::compose(bay+V3{0,.060f,0}),id+1,false);
            }
        }
    }
    if (fxEnabled && !race.freeDrive() && !filmCamera) drawRoute(race,viewBounds);
    if (fxEnabled && navigation && race.freeDrive()) drawNavigation(*navigation);
    else drawnNavigation_=nullptr;

    const float tailNight=1.f-smooth(-.13f,.065f,weather.sunDirection().y);
    const float npcHeadlights=std::max(tailNight,smooth(.12f,.58f,lighting.beamPower));
    const float npcFrontLights=rf::mix(.36f,1.f,npcHeadlights);
    const float racerBodyReach=traffic_detail::window(true,followSpeed_).body;
    const float trafficBodyReach=race.trafficBodyVisibilityReach();
    constexpr float racerTailReach=470.f;
    const float trafficTailReach=race.trafficTailVisibilityReach();
    constexpr float racerHeadReach=428.f,trafficHeadReach=338.f;
    const float npcRaceHeadReach=rf::mix(278.f,racerHeadReach,npcHeadlights);
    const float npcTrafficHeadReach=std::max(rf::mix(245.f,trafficHeadReach,npcHeadlights),
        trafficBodyReach+rf::mix(26.f,100.f,npcHeadlights));
    const float npcTailLampGain=trafficRunningGain(tailNight);
    const float npcTailFill=rf::mix(.27f,.16f,npcHeadlights);
    constexpr unsigned farDetail=vehicleMeshLods-1u;
    const auto trafficLights=trafficLightBudget(runtimeBudget_,options_.geometry);
    const auto authoredNpc=[&](const VehicleArt& art,const Vehicle& vehicle,const Mat4& pose,
                               float distance,unsigned index,unsigned indicators,float reach,float spawn) {
        if (!lightsEnabled || !art.hasAuthoredLights()) return;
        const VehicleLampState state{npcHeadlights>0.f,vehicle.brake>.015f,vehicle.gear<0,indicators};
        const bool compact=runtimeBudget_.active();
        const float frontFade=compact?spawn*trafficLights.fade(distance):spawn;
        const float detail=1.f-npcRearBankBlend(distance,options_.localLights,compact);
        const float rearFade=spawn*npcRearVisibility(distance,weather.fog,reach)*detail;
        // The wet specular point can lie beyond a short KHR culling range.
        // Bound the near-field LEDs by the same axle plane as the far banks.
        float radius=0.f;
        if (rearFade>0.f && lighting.rearRoadFilm>0.f) {
            const auto& spec=carSpec(art.model());
            const auto plane=rearPlane(vehicle.wheels,pose,spec.ride);
            const auto chassis=pose*rf::compose({0,0,-spec.massCenter()});
            for (unsigned bank=0;bank<3;++bank) {
                const auto& lamp=art.rearBank(bank,state);
                if (lamp.intensity<=0.f) continue;
                const auto mirror=rearMirror(rf::transformPoint(chassis,lamp.position),
                    camera.position,plane.ground,plane.normal);
                radius=std::max(radius,npcMirrorReach(lighting.rearRoadFilm,mirror.range));
            }
        }
        // Rear banks follow the vehicle fade independently of beam distance.
        if (compact && frontFade<=0.f && !state.reverse && !state.indicators) return;
        art.drawAuthoredLights(pose,state,index,rearFade,frontFade,radius,
            lighting.beamScattering*.085f*(1.f-smooth(24.f,84.f,distance)),compact?trafficLights.beamReach:0.f);
    };
    const auto npcLensGain=[&](VehicleLook& look,float distance,float reach,float bodyReach,float spawn) {
        // Fade the last subpixel triangles into the bank proxy *before* the
        // vehicle mesh retires. Do not apply this second taper to its spill.
        const float gain=spawn*npcRearVisibility(distance,weather.fog,reach)*
            (1.f-smooth(.78f*bodyReach,bodyReach,distance));
        look.brakeLampGain=1.26f*gain;
        look.indicatorVisibility=gain;
        look.tailLampGain=npcTailLampGain*gain;
        look.rearLampFill=npcTailFill*gain;
    };
    const auto queueNpcRear=[&](const VehicleArt& art,const Vehicle& vehicle,const Mat4& pose,
                               float distance,unsigned lod,unsigned index,float reach,float spawn) {
        if (!index || !lightsEnabled || spawn<=0.f) return;
        const float fade=npcRearVisibility(distance,weather.fog,reach);
        if (fade<=0.f) return;
        const RearLights rear{&art,&vehicle.damage,pose,lod,index,distance,
            smooth(.015f,.86f,vehicle.brake),npcHeadlights,spawn,camera.position,vehicle.wheels};
        if (fxEnabled) {
            if (!art.hasAuthoredLights() && (rear.brake>0.f || tailNight*rear.running>0.f) && distance<55.f)
                drawRearLensGlow(rear,1.26f*fade*(1.f-smooth(24.f,55.f,distance)),tailNight);
            addNpcRearGlow(rear,viewBounds,pixelsAtOneMetre,tailNight,weather.fog,reach);
        }
        // Every visible rear bank has a receiver. Presets affect how soon
        // we combine the LEDs, never which cars can reflect in wet asphalt.
        if (lighting.rearRoadFilm<=0.f && !art.hasAuthoredLights() &&
            (options_.geometry<3u || options_.localLights<3u)) return;
        drawRearLightSpill(rear,lighting.rearRoadFilm,fade);
    };
    const bool refinedVehicles=options_.geometry>=3u && options_.materialDetail>=3u;
    const auto paintFilm=[&](const Vehicle& vehicle,V3 center) {
        // The saved value follows water lifted off the tyres. Direct rainfall
        // also beads on stationary paint and glazing. Shelter attenuates only
        // this extra layer, so a wet car stays wet under a span.
        if (!refinedVehicles || weather.rain<=.001f) return vehicle.bodyWetness;
        const float beads=.66f*smooth(.0f,.88f,weather.rain)*rainExposure(center);
        return rf::mix(vehicle.bodyWetness,1.f,beads);
    };
    const auto& shadowSettings=renderer_.settings().effective;
    const float underbody=underbodyOcclusion(shadowSettings.ambientOcclusion!=gfx::Quality::Off,
        shadowSettings.shadows!=gfx::Quality::Off,tailNight,weather.wetness);
    const auto contactShades=[&](const Vehicle& vehicle,const Mat4& pose,const std::array<Wheel,4>& wheels,
                                 float distance,uint64_t serial,bool primary=false) {
        const bool compact=!primary && runtimeBudget_.active();
        const float reach=compact?trafficLights.floorReach:(options_.geometry>=2u?38.f:24.f);
        if (!fxEnabled || distance>=reach || preloadView) return;
        const float visibility=1.f-smooth(.62f*reach,reach,distance);
        // Retire individual tread patches before their projected height
        // falls under one pixel. The larger underbody can still read well.
        const float tread=compact?trafficLights.tread(distance):1.f-smooth(11.f,19.f,distance);
        vehicleContacts(vehicle.spec(),pose,wheels,vehicle.damage,tyreShade_,serial,visibility,underbody,
            [&](const gfx::Draw& draw) { renderer_.submit(draw); },tread,.048f,primary);
    };
    const auto exhaustSample=vfx.takeExhaustSample();
    const auto visibleHeadlightSpill=[&](V3 center,const Mat4& pose,float distance) {
        return lightsEnabled && npcHeadlights>.04f && seesTrafficBeam(viewBounds,center,pose,distance,trafficLights);
    };
    std::optional<DriverAppearance> appearance;
    if (character) {
        const auto& profile=careerProfile(*character);
        appearance=DriverAppearance{profile.skin,profile.hair,profile.shirt,profile.accent,unsigned(*character),profile.woman};
    }
    for (unsigned i=0;i<race.racers.size();++i) {
        const auto& actor=race.racers[i];
        const auto& vehicle=actor.vehicle;
        const auto pose=i?vehicle.pose(alpha):body;
        const V3 center=i?rf::transformPoint(pose,{}):car;
        const V3 delta=center-camera.position;
        const float squared=rf::dot(delta,delta);
        const float reach=i?std::max({racerBodyReach,npcRaceHeadReach,npcRearRange(racerTailReach,weather.fog)}):racerBodyReach;
        if (squared>reach*reach) continue;
        const float distance=std::sqrt(squared);
        auto& art=i?vehicleArt(vehicle.model):playerArt;
        if (i) authoredNpc(art,vehicle,pose,distance,i,race.litIndicators(i),racerTailReach,1.f);
        else if (lightsEnabled) art.drawAuthoredLights(pose,
            {bool(race.carLights),vehicle.brake>0.f,vehicle.gear<0,race.litIndicators(i)},i,
            1.f,1.f,0.f,.62f*lighting.beamScattering);
        if (i && squared>15.f*15.f &&
            !viewBounds.sees(center,{vehicle.spec().length*.5f,1.f,vehicle.spec().length*.5f},reach,3.f)) {
            if (visibleHeadlightSpill(center,pose,distance))
                drawNpcBeam(art,farDetail,pose,distance,npcHeadlights,vehicle.damage,i);
            continue;
        }
        if (distance>racerBodyReach) {
            queueNpcRear(art,vehicle,pose,distance,farDetail,i,racerTailReach,1.f);
            if (fxEnabled && i) drawHeadlightOptics(art,farDetail,pose,vehicle.damage,viewBounds,pixelsAtOneMetre,distance,npcFrontLights,
                lighting.night,npcRaceHeadReach,false);
            continue;
        }
        const float headlight=i==0?float(race.carLights):npcHeadlights;
        const auto wheels=vehicle.renderWheels(alpha,pose);
        VehicleLook look{vehicle.color,vehicle.bodyStyle,&vehicle.damage,headlight,vehicle.brake,
            paintFilm(vehicle,center),vehicle.bodyDirt,vehicle.steering,vehicle.gear<0,vehicle.speed,vehicle.rpm,
            vehicle.spoilerDeployment,i!=0u || !bumperOnly || filmCamera};
        const auto id=(1ull<<46)+i*256u;
        look.stableShadow=(!i || distance<=154.f) && shadowSettings.shadows!=gfx::Quality::Off;
        look.indicators=distance<108.f?race.litIndicators(i):0u;
        if (i) {
            look.npc=true;
            look.drawInCamera=!vehicleOccluded(art,pose,distance);
            if (!look.drawInCamera && !lightsEnabled) continue;
            look.headlampGain=trafficHeadlampGain(tailNight);
            npcLensGain(look,distance,racerTailReach,racerBodyReach,1.f);
            look.frontLampFill=npcFrontLights-npcHeadlights;
        } else {
            // Keep the running optic distinct from braking under night exposure.
            // A disabled circuit remains completely dark.
            // VehicleArt already applies the weathered cover once to the lens.
            look.tailLampGain=playerRunningGain(tailNight);
            look.brakeLampGain=rf::mix(2.15f,2.32f,tailNight);
        }
        if (look.drawInCamera && (!i || distance<=168.f)) contactShades(vehicle,pose,wheels,distance,(1ull<<52)+uint64_t(i)*8u,!i);
        // Sealed GLBs have no opening through which the driver can see.
        // Keep the outside mesh for shadows and reflections, just as in Bumper.
        auto exterior=look;
        if (!i && cockpit && art.usesFittedCockpit()) exterior.drawInCamera=false;
        const auto lod=art.draw(pose,exterior,wheels,distance,id,i==0,options_.geometry,&vehicleStructures);
        if (fxEnabled) drawHeadlightOptics(art,lod,pose,vehicle.damage,viewBounds,pixelsAtOneMetre,distance,i?npcFrontLights:headlight,
            lighting.night,i?npcRaceHeadReach:racerHeadReach,i==0u);
        if (i && distance>168.f) {
            queueNpcRear(art,vehicle,pose,distance,lod,i,racerTailReach,1.f);
            continue;
        }
        if (lightsEnabled) drawTurnLights(art,lod,pose,look,camera.position,distance,i);
        if (fxEnabled && exhaustSample && *exhaustSample==i%3u && look.drawInCamera)
            vfx.exhaust(vehicle,pose,art.fitment(),weather,distance);
        const auto driverView=i?DriverView::Exterior:
            cockpit?DriverView::Cockpit:DriverView::PlayerExterior;
        drivers_.draw(art,pose,look,distance,id,float(weather.seconds),options_.geometry,
            i!=0u || !race.freeDrive(),driverView,i==0u && appearance?&*appearance:nullptr);
        if (!lightsEnabled) continue;
        if (i==0) {
            drawPlayerLights(art,lod,pose,look,lighting,wheels,camera.position);
            // Small, intermittent afterfire follows actual exhaust outlets
            // and the live valve, without leaving a wake when it closes.
            if (fxEnabled && player.nitrousFlow>.022f && player.hasNitrous() && !spec.electric && !vehicle.disabled() && !preloadView) {
                const auto rear=rf::transformVector(pose,{0,0,-1});
                const float rhythm=float(std::fmod(weather.seconds,1000.));
                const float pulse=smooth(.12f,.85f,.63f*std::sin(rhythm*35.f)+.37f*std::sin(rhythm*51.f));
                const float jet=rf::clamp(player.nitrousFlow)*(.12f+.50f*pulse);
                V3 centerOfJets{};
                unsigned count=0;
                for (unsigned bank=0;bank<3u;++bank) {
                    const auto& b=art.fitment().exhaust(bank);
                    if (!b.valid) continue;
                    const auto tip=rf::transformPoint(pose,{(b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f,
                        b.min.z-spec.massCenter()-.069f});
                    centerOfJets+=tip;
                    ++count;
                    if (!look.drawInCamera || cockpit) continue;
                    if (options_.particles && jet>.18f)
                        drawInkFlame(sceneSprites_,tip,rear,jet,weather.seconds);
                }
                if (count && options_.localLights && jet>.18f && options_.particles) {
                    const auto p=centerOfJets/float(count)+rear*.28f;
                    auto spill=gfx::spotLightLumens(p,rear*.65f-up,(jet-.18f)*270.f,2.4f,.42f,1.2f,
                        {1.f,.32f,.068f,1.f});
                    spill.fogScattering=.31f;
                    spill.castShadow=false;
                    renderer_.light(spill);
                }
            }
        } else {
            if (visibleHeadlightSpill(center,pose,distance)) drawNpcBeam(art,lod,pose,distance,npcHeadlights,vehicle.damage,i);
            queueNpcRear(art,vehicle,pose,distance,lod,i,racerTailReach,1.f);
        }
    }
    for (const auto& traffic:race.traffic()) {
        const auto& vehicle=traffic.vehicle;
        const auto physicalPose=vehicle.pose(alpha);
        const auto center=rf::transformPoint(physicalPose,{});
        const float distance=rf::distance(center,camera.position);
        const float reach=std::max(npcTrafficHeadReach,npcRearRange(trafficTailReach,weather.fog));
        const auto& bounds=vehicle.spec();
        const float halfLength=std::max(2.8f,bounds.length*.61f);
        const bool visible=distance<=12.f || viewBounds.sees(center,{halfLength,bounds.height,halfLength},
            std::max(reach,trafficBodyReach+160.f),3.f);
        if (distance>reach) {
            if (visible && trafficStream_.enabled && !vehicles_[unsigned(vehicle.model)] &&
                !predictionFailed_[unsigned(vehicle.model)])
                trafficStream_.request(vehicle.model,distance+80.f);
            continue;
        }
        const unsigned index=fieldSize+traffic.id;
        const auto id=(1ull<<48)+uint64_t(traffic.id)*256u;
        auto pose=physicalPose;
        auto& art=trafficArt(vehicle.model,id,distance,visible,distance+(visible?0.f:420.f),pose);
        const float lightFade=smooth(0.f,.7f,traffic.lightFadeSeconds);
        authoredNpc(art,vehicle,pose,distance,index,traffic.litIndicators(),trafficTailReach,lightFade);
        if (!visible) {
            if (visibleHeadlightSpill(center,pose,distance))
                drawNpcBeam(art,farDetail,pose,distance,npcHeadlights*lightFade,vehicle.damage,index);
            continue;
        }
        if (distance>trafficBodyReach) {
            queueNpcRear(art,vehicle,pose,distance,farDetail,index,trafficTailReach,lightFade);
            if (fxEnabled) drawHeadlightOptics(art,farDetail,pose,vehicle.damage,viewBounds,pixelsAtOneMetre,distance,npcFrontLights*lightFade,
                lighting.night,npcTrafficHeadReach,false);
            if (visibleHeadlightSpill(center,pose,distance))
                drawNpcBeam(art,farDetail,pose,distance,npcHeadlights*lightFade,vehicle.damage,index);
            continue;
        }
        VehicleLook look{vehicle.color,vehicle.bodyStyle,&vehicle.damage,npcHeadlights,vehicle.brake,
            paintFilm(vehicle,center),vehicle.bodyDirt,vehicle.steering,vehicle.gear<0,vehicle.speed,vehicle.rpm,
            vehicle.spoilerDeployment};
        look.npc=true;
        // Suppress only the camera mesh. A hidden truck can still cast a
        // shadow or illuminate the street visible around a corner.
        look.drawInCamera=!vehicleOccluded(art,pose,distance);
        if (!look.drawInCamera && !lightsEnabled) continue;
        look.headlampGain=trafficHeadlampGain(tailNight)*lightFade;
        npcLensGain(look,distance,trafficTailReach,trafficBodyReach,lightFade);
        look.frontLampFill=npcFrontLights-npcHeadlights;
        const bool nearby=distance<=154.f;
        look.stableShadow=nearby && shadowSettings.shadows!=gfx::Quality::Off;
        look.indicators=traffic.litIndicators();
        auto wheels=vehicle.renderWheels(alpha,physicalPose);
        if (nearby && look.drawInCamera) contactShades(vehicle,physicalPose,wheels,distance,(1ull<<53)+uint64_t(traffic.id)*8u);
        if (art.model()!=vehicle.model) {
            const auto& source=carSpec(art.model());
            for (unsigned w=0;w<wheels.size();++w) {
                const auto offset=wheels[w].springLength-(bounds.ride+wheelMountHeight-bounds.radius(w<2u));
                wheels[w].springLength=source.ride+wheelMountHeight-source.radius(w<2u)+offset*source.height/bounds.height;
            }
        }
        const auto lod=art.draw(pose,look,wheels,distance,id,false,options_.geometry,&vehicleStructures);
        if (fxEnabled) drawHeadlightOptics(art,lod,pose,vehicle.damage,viewBounds,pixelsAtOneMetre,distance,npcFrontLights*lightFade,
            lighting.night,npcTrafficHeadReach,false);
        // At long range use the last body LOD and real lamp positions.
        // Occupants, exhaust, contact shadows and signal spills stay local.
        if (!nearby) {
            if (visibleHeadlightSpill(center,pose,distance))
                drawNpcBeam(art,lod,pose,distance,npcHeadlights*lightFade,vehicle.damage,index);
            queueNpcRear(art,vehicle,pose,distance,lod,index,trafficTailReach,lightFade);
            continue;
        }
        if (lightsEnabled) drawTurnLights(art,lod,pose,look,camera.position,distance,index);
        if (fxEnabled && exhaustSample && *exhaustSample==(fieldSize+traffic.id)%3u)
            vfx.exhaust(vehicle,pose,art.fitment(),weather,distance);
        drivers_.draw(art,pose,look,distance,id,float(weather.seconds),options_.geometry,false,
            DriverView::Exterior,nullptr,traffic.occupiedSeats);
        if (visibleHeadlightSpill(center,pose,distance))
            drawNpcBeam(art,lod,pose,distance,npcHeadlights*lightFade,vehicle.damage,index);
        queueNpcRear(art,vehicle,pose,distance,lod,index,trafficTailReach,lightFade);
    }
    gfx::Material coneMaterial;
    coneMaterial.roughness=.54f;
    for (const auto& cone:race.trafficCones()) {
        const auto state=race.world().interpolatedState(cone.body,alpha);
        if (!viewBounds.sees(state.position,{.42f,.42f,.42f},230.f,.5f)) continue;
        submit(renderer_,trafficConeMesh_,coneMaterial,rf::compose(state.position,state.rotation),
            (1ull<<49)+cone.body.value,false);
    }
    for (const auto& fragment:race.debris()) {
        const auto state=race.world().interpolatedState(fragment.body,alpha);
        const float reach=rf::distance(state.position,camera.position);
        if (reach>42.f || (reach>24.f && !viewBounds.sees(state.position,{2.f,1.f,2.f},42.f))) continue;
        const auto pose=rf::compose(state.position,state.rotation)*rf::compose({},fragment.meshRotation);
        vehicleArt(fragment.model).fragment(pose,fragment.panel,fragment.pivot,
            std::span(fragment.scars).first(fragment.scarCount),fragment.color,fragment.bodyStyle,
            (1ull<<47)+uint64_t(fragment.body.value)*256u);
    }
    if (!fxEnabled) return camera;
    drawCityWeather(weather,car,ahead);
    if (minimalPreset_ && !preloadView)
        appendMinimalRain(sceneSprites_,viewBounds,weather,planarVelocity,1.f,lighting.night,&world.rainCover);
    vfx.draw(renderer_,viewBounds,sceneSprites_,world.rainCover,options_.localLights!=0,sparkTracking);
    if (!sceneSprites_.empty()) renderer_.particles(sceneSprites_);
    return camera;
}

} // namespace relay
