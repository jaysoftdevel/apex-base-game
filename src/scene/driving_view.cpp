#include "scene.hpp"
#include "career_profile.hpp"
#include "view_bounds.hpp"
#include "draw_helpers.hpp"
#include "vehicle_headlighting.hpp"

#include <algorithm>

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
                        std::optional<CareerCharacter> character) {
    const auto& player=race.racers.front().vehicle;
    auto& playerArt=vehicleArt(player.model);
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
    const bool cabinView=!frontView && view==CameraView::Cockpit;
    const bool cabinOrbit=cabinView && orbitInput.dragging && !filmCamera;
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
        followYaw_=cut_?heading:std::remainder(followYaw_+
            std::remainder(heading-followYaw_,turn)*rf::dampingWeight(7.5f,dt),turn);
        follow=rf::forward(followYaw_,0.f);
    }

    const auto& spec=player.spec();
    const float speed=player.speed;
    followSpeed_=cut_?speed:rf::mix(followSpeed_,speed,rf::dampingWeight(6.f,dt));
    const float stretch=rf::clamp(followSpeed_/62.f);
    const float followDistance=(close?4.63f:far?9.35f:5.88f)+stretch*(far?1.62f:1.27f);
    const float followHeight=(close?1.27f:far?2.82f:1.62f)+stretch*.30f;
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
    const bool drivingCamera=!filmCamera && !frontView && !race.finished();
    const bool boostCamera=drivingCamera && player.hasNitrous();
    const float step=std::clamp(dt,0.f,.10f);
    if (player.hasNitrous()) {
        const float overdrive=boostCamera?.55f*rf::clamp(player.overdrive)*(1.f-inspect):0.f;
        const float flow=boostCamera?rf::clamp(player.nitrousFlow)*(1.f-inspect):0.f;
        boostView_=rf::mix(boostView_,overdrive,rf::dampingWeight(overdrive>boostView_?10.4f:3.9f,step));
        nitrousView_=rf::mix(nitrousView_,flow,rf::dampingWeight(flow>nitrousView_?21.f:6.f,step));
        nitrousLag_=rf::mix(nitrousLag_,flow,rf::dampingWeight(4.5f,step));
    } else {
        boostView_=nitrousView_=nitrousLag_=nitrousPhase_=0.f;
    }
    const float onset=std::max(0.f,nitrousView_-nitrousLag_);
    if (nitrousView_>.001f)
        nitrousPhase_=std::fmod(nitrousPhase_+step*(.65f+1.50f*nitrousView_),1.f);
    const float viewFov=bumper?8.f:hood?7.f:far?3.f:close?-2.f:0.f;
    const float lensFov=cockpit?std::clamp(options_.fieldOfView+2.f,53.f,68.f):
        options_.fieldOfView+rf::mix(viewFov+stretch*(hood || bumper?9.f:13.f),-5.f,inspect);
    const float ordinaryFov=lensFov+(boostCamera?boostView_*(cockpit?3.4f:mountedView?6.6f:9.f):0.f);
    float fov=ordinaryFov;
    if (boostCamera) {
        if (mountedView || cabinView)
            fov-=(cabinView?5.f:6.f)*nitrousView_+.8f*onset;
        else
            fov=std::min(lensFov+17.6f,rf::mix(ordinaryFov,lensFov+17.f,nitrousView_)+1.6f*onset);
    }
    const bool boostChase=boostCamera && !mountedView && !cabinView && nitrousView_>.001f;
    if (boostChase) {
        // Dolly forward as the lens widens, keeping the car centered with a mild push-in.
        const auto axis=rf::normalized(cameraTarget_-eye);
        const float carDepth=std::max(0.f,rf::dot(car+up*.35f-eye,axis));
        const float pushIn=1.f+.135f*nitrousView_+.046f*onset;
        const float sizeRatio=std::tan(ordinaryFov*rf::pi/360.f)/(std::tan(fov*rf::pi/360.f)*pushIn);
        eye+=axis*(carDepth*(1.f-sizeRatio)*(1.f-inspect));
    }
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
        eye.y+=noise*.029f;
    }
    eye.y=std::max(eye.y,cityCameraSurface(eye)+(mountedView?.12f:.38f));
    const float nearPlane=cockpit?.034f:bumperOnly?.048f:hoodOnly?.065f:.12f;
    auto direction=rf::normalized(cameraTarget_-eye);
    if (boostChase) {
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
    camera.farPlane=std::max(renderer_.settings().effective.viewDistance,lightVisibility+10.f);
    const auto focusPoint=frontView?focus:car+up*.48f;
    const Shot shot=cockpit?Shot::Cockpit:inspect>.42f?Shot::Orbit:mountedView?Shot::Hood:close?Shot::Close:Shot::Chase;
    const float focusDepth=cockpit?rf::mix(24.f,44.f,stretch):mountedView?rf::mix(27.f,48.f,stretch):
        rf::dot(focusPoint-camera.position,camera.direction);
    applyLens(camera,shot,dt,focusDepth);
    const ViewBounds viewBounds(camera,aspect_);
    const VehicleStructureView vehicleStructures(camera,aspect_);
    auto& world=*city_;
    const auto& weather=race.weather();
    if (!filmCamera) {
        windshieldWeather_.advance(weather.rain,planarSpeed,dt);
        const auto& windshield=playerArt.windshieldCorners();
        if (drivingCamera && cockpit && windshield && !player.damage.missing(CrashPart::Windshield))
            camera.windshield=projectGlassRain(windshieldWeather_,viewBounds,*windshield,body,camera.nearPlane,
                                               weather.wind-planarVelocity);
    }
    const float streaks=rf::clamp(nitrousView_*1.09f+nitrousLag_*.16f+.33f*onset);
    const float deformation=std::clamp((nitrousView_-nitrousLag_)*3.1f+.22f*nitrousView_,-1.f,1.f);
    gfx::SpeedEffects speedEffects;
    if (boostCamera && (nitrousView_>.001f || streaks>.001f)) {
        speedEffects={rf::clamp(nitrousView_*1.17f+.29f*onset),streaks,deformation,nitrousPhase_,nitrousView_*.62f};
        if (cockpit) speedEffects.subject={.50f,.045f,.64f,.34f};
        else if (hoodOnly) speedEffects.subject={.50f,.021f,.43f,.27f};
        else if (!bumperOnly) speedEffects.subject=vehicleScreenBounds(viewBounds,body,spec,camera.nearPlane);
    }
    if (!filmCamera) forecastRoadAhead(car,player.state.velocity,dt,navigation);
    else roadReadAhead_={};
    const unsigned renderHeight=renderer_.statistics().renderHeight;
    const float pixelsAtOneMetre=float(renderHeight?renderHeight:720u)/(2.f*viewBounds.vertical);
    const auto lighting=beginCityFrame(camera,weather,car,planarSpeed,inspect,dt,speedEffects,&race,alpha);
    if (nonPlayerActorsEnabled && !filmCamera) drawPedestrians(world,camera,weather);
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
            bar(top,{10.51f,.145f,.14f},8);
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
    if (!race.freeDrive() && !filmCamera) drawRoute(race,camera);
    if (navigation && race.freeDrive()) drawNavigation(*navigation);
    else drawnNavigation_=nullptr;

    const float npcHeadlights=smooth(.12f,.58f,lighting.beamPower);
    const float tailNight=1.f-smooth(-.13f,.065f,weather.sunDirection().y);
    constexpr float racerBodyReach=168.f,trafficBodyReach=154.f;
    constexpr float racerTailReach=470.f;
    const float trafficTailReach=race.trafficTailVisibilityReach();
    constexpr float racerHeadReach=428.f,trafficHeadReach=338.f;
    const bool nightOptics=tailNight>.008f || npcHeadlights>.04f;
    const float npcTailLampGain=rf::mix(1.f,1.56f,tailNight);
    constexpr unsigned farDetail=vehicleMeshLods-1u;
    const float reflectionReach=rf::mix(62.f,103.f,lighting.rearRoadFilm);
    const unsigned reflectionBudget=std::array{1u,2u,3u,4u}[options_.localLights];
    std::array<RearLights,5> rearCandidates{};
    auto rearReflectors=std::span(rearCandidates).first(reflectionBudget+1u);
    // The street lights have already been submitted by drawWorld.
    lightSprites_.clear();
    const auto queueNpcRear=[&](const VehicleArt& art,const Vehicle& vehicle,const Mat4& pose,
                               float distance,unsigned lod,unsigned index,float reach,float visibility) {
        if ((npcHeadlights<=0.f && vehicle.brake<=.06f) || visibility<=0.f ||
            (vehicle.damage.missing(CrashPart::LeftTaillight) && vehicle.damage.missing(CrashPart::RightTaillight))) return;
        const RearLights rear{&art,&vehicle.damage,pose,lod,index,distance,
            smooth(.06f,.88f,vehicle.brake),npcHeadlights,visibility};
        addNpcRearGlow(rear,viewBounds,pixelsAtOneMetre,tailNight,reach);
        if (lighting.rearRoadFilm<=0.f || distance>=reflectionReach) return;
        const auto area=rf::transformPoint(pose,{0.f,-.62f,-6.5f});
        if (!viewBounds.sees(area,{5.5f,3.8f,12.f},reflectionReach+12.f)) return;
        auto farthest=std::ranges::max_element(rearReflectors,{},&RearLights::distance);
        if (distance<farthest->distance) *farthest=rear;
    };
    const auto exhaustSample=vfx.takeExhaustSample();
    const auto visibleHeadlightSpill=[&](V3 center,const Mat4& pose,float distance) {
        return npcHeadlights>.04f && seesTrafficBeam(viewBounds,center,pose,distance);
    };
    std::optional<DriverAppearance> appearance;
    if (character) {
        const auto& profile=careerProfile(*character);
        appearance=DriverAppearance{profile.skin,profile.hair,profile.shirt,profile.accent,unsigned(*character),profile.woman};
    }
    for (unsigned i=0;i<race.racers.size();++i) {
        const auto& actor=race.racers[i];
        const auto& vehicle=actor.vehicle;
        const auto pose=vehicle.pose(alpha);
        const V3 center=rf::transformPoint(pose,{});
        const V3 delta=center-camera.position;
        const float squared=rf::dot(delta,delta);
        const float reach=i && nightOptics?std::max(racerHeadReach,racerTailReach):racerBodyReach;
        if (squared>reach*reach) continue;
        const float distance=std::sqrt(squared);
        if (i && squared>15.f*15.f &&
            !viewBounds.sees(center,{vehicle.spec().length*.5f,1.f,vehicle.spec().length*.5f},reach,3.f)) {
            if (visibleHeadlightSpill(center,pose,distance))
                drawNpcBeam(vehicleArt(vehicle.model),farDetail,pose,distance,npcHeadlights,vehicle.damage,i);
            continue;
        }
        auto& art=i?vehicleArt(vehicle.model):playerArt;
        if (distance>racerBodyReach) {
            queueNpcRear(art,vehicle,pose,distance,farDetail,i,racerTailReach,1.f);
            if (i) drawHeadlightOptics(art,farDetail,pose,vehicle.damage,viewBounds,pixelsAtOneMetre,distance,npcHeadlights,
                lighting.night,racerHeadReach,false);
            continue;
        }
        const float headlight=i==0?float(race.carLights):npcHeadlights;
        const auto wheels=vehicle.interpolatedWheels(alpha);
        VehicleLook look{vehicle.color,vehicle.bodyStyle,&vehicle.damage,headlight,vehicle.brake,
            vehicle.bodyWetness,vehicle.bodyDirt,vehicle.steering,vehicle.gear<0,vehicle.speed,vehicle.rpm,
            vehicle.spoilerDeployment,i!=0u || !bumperOnly || filmCamera};
        const auto id=(1ull<<46)+i*256u;
        look.indicators=distance<108.f?race.litIndicators(i):0u;
        if (i) {
            look.headlampGain=trafficHeadlampGain;
            look.tailLampGain=npcTailLampGain;
        }
        const auto lod=art.draw(pose,look,wheels,distance,id,i==0,options_.geometry,&vehicleStructures);
        drawHeadlightOptics(art,lod,pose,vehicle.damage,viewBounds,pixelsAtOneMetre,distance,headlight,
            lighting.night,racerHeadReach,i==0u);
        drawTurnLights(art,lod,pose,look,camera.position,distance,i);
        if (exhaustSample && *exhaustSample==i%3u && look.drawInCamera)
            vfx.exhaust(vehicle,pose,art.fitment(),weather,distance);
        const auto driverView=i?DriverView::Exterior:
            cockpit && !filmCamera?DriverView::Cockpit:DriverView::PlayerExterior;
        drivers_.draw(art,pose,look,distance,id,float(weather.seconds),options_.geometry,
            i!=0u || !race.freeDrive(),driverView,i==0u && appearance?&*appearance:nullptr);
        if (i==0) {
            drawPlayerLights(art,lod,pose,look,lighting,wheels);
        } else {
            if (visibleHeadlightSpill(center,pose,distance)) drawNpcBeam(art,lod,pose,distance,npcHeadlights,vehicle.damage,i);
            queueNpcRear(art,vehicle,pose,distance,lod,i,racerTailReach,1.f);
        }
    }
    for (const auto& traffic:race.traffic()) {
        const auto& vehicle=traffic.vehicle;
        const auto pose=vehicle.pose(alpha);
        const auto center=rf::transformPoint(pose,{});
        const float distance=rf::distance(center,camera.position);
        const float reach=nightOptics?std::max(trafficHeadReach,trafficTailReach):trafficBodyReach;
        if (distance>reach) continue;
        const unsigned index=fieldSize+traffic.id;
        const float lightFade=smooth(0.f,.7f,traffic.lightFadeSeconds);
        if (distance>12.f && !viewBounds.sees(center,{2.8f,1.f,2.8f},reach,3.f)) {
            if (visibleHeadlightSpill(center,pose,distance))
                drawNpcBeam(vehicleArt(vehicle.model),farDetail,pose,distance,npcHeadlights*lightFade,vehicle.damage,index);
            continue;
        }
        auto& art=vehicleArt(vehicle.model);
        if (distance>trafficBodyReach) {
            queueNpcRear(art,vehicle,pose,distance,farDetail,index,trafficTailReach,lightFade);
            drawHeadlightOptics(art,farDetail,pose,vehicle.damage,viewBounds,pixelsAtOneMetre,distance,npcHeadlights*lightFade,
                lighting.night,trafficHeadReach,false);
            if (visibleHeadlightSpill(center,pose,distance))
                drawNpcBeam(art,farDetail,pose,distance,npcHeadlights*lightFade,vehicle.damage,index);
            continue;
        }
        VehicleLook look{vehicle.color,vehicle.bodyStyle,&vehicle.damage,npcHeadlights,vehicle.brake,
            vehicle.bodyWetness,vehicle.bodyDirt,vehicle.steering,vehicle.gear<0,vehicle.speed,vehicle.rpm,
            vehicle.spoilerDeployment};
        look.headlampGain=trafficHeadlampGain*lightFade;
        look.tailLampGain=npcTailLampGain*lightFade;
        const auto id=(1ull<<48)+uint64_t(traffic.id)*256u;
        if (traffic.turnSignal &&
            std::fmod(weather.seconds*1.35+double(traffic.id%7u)*.061,1.)<.48)
            look.indicators=1u<<unsigned(traffic.turnSignal>0);
        else if (!traffic.turnSignal) look.indicators=traffic.indicator.lit();
        const auto lod=art.draw(pose,look,vehicle.interpolatedWheels(alpha),distance,id,false,options_.geometry,&vehicleStructures);
        drawHeadlightOptics(art,lod,pose,vehicle.damage,viewBounds,pixelsAtOneMetre,distance,npcHeadlights*lightFade,
            lighting.night,trafficHeadReach,false);
        drawTurnLights(art,lod,pose,look,camera.position,distance,index);
        if (exhaustSample && *exhaustSample==(fieldSize+traffic.id)%3u)
            vfx.exhaust(vehicle,pose,art.fitment(),weather,distance);
        drivers_.draw(art,pose,look,distance,id,float(weather.seconds),options_.geometry,false,
            DriverView::Exterior,nullptr,traffic.occupiedSeats);
        if (visibleHeadlightSpill(center,pose,distance))
            drawNpcBeam(art,lod,pose,distance,npcHeadlights*lightFade,vehicle.damage,index);
        queueNpcRear(art,vehicle,pose,distance,lod,index,trafficTailReach,lightFade);
    }
    if (!lightSprites_.empty()) renderer_.particles(lightSprites_);
    const auto spare=std::ranges::max_element(rearReflectors,{},&RearLights::distance);
    const float reflectionEdge=std::min(reflectionReach,spare->distance);
    for (const auto& rear:rearReflectors) {
        if (rear.art && &rear!=&*spare)
            drawRearLightSpill(rear,lighting.rearRoadFilm,smooth(0.f,12.f,reflectionEdge-rear.distance));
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
    drawCityWeather(weather,car,ahead);
    vfx.draw(renderer_,camera,aspect_);
    return camera;
}

} // namespace relay
