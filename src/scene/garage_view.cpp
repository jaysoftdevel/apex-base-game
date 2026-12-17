#include "scene.hpp"
#include "draw_helpers.hpp"
#include "scenery/workshop_interiors.hpp"

namespace relay {

using namespace scene_detail;

namespace {
float keepWorkshopCameraClear(V3& eye,V3& target,const WorkshopCameraBounds& room,
                             WorkshopRoom role,const GarageSite* site) {
    target.y=std::clamp(target.y,room.minimum.y+.08f,room.maximum.y-.10f);
    eye.y=std::max(eye.y,room.minimum.y);
    const auto travel=eye-target;
    const auto limit=[](float delta,float origin,float lo,float hi) {
        if (delta>.001f) return (hi-origin)/delta;
        if (delta<-.001f) return (lo-origin)/delta;
        return 1.f;
    };
    float reach=std::min({1.f,limit(travel.x,target.x,room.minimum.x,room.maximum.x),
        limit(travel.y,target.y,room.minimum.y,room.maximum.y),
        limit(travel.z,target.z,room.minimum.z,room.maximum.z)});
    const V3 padding{.23f,.23f,.23f};
    const auto bays=scenery::workshopViewBays(role,site);
    for (const auto& bay:bays.active()) {
        const auto half=bay.halfExtent();
        const auto center=bay.center+V3{0,half.y,0};
        const float hit=rf::rayBox(target,travel,{center-half-padding,center+half+padding});
        if (hit>0.f && hit<reach) reach=hit;
    }
    eye=target+travel*reach;
    return reach;
}
}

void Scene::applyLens(gfx::Camera& camera,Shot shot,float dt,float subjectDistance) {
    if (camera.optics) {
        camera.fovDegrees=camera.optics->verticalFovDegrees();
        return;
    }
    const auto& effective=renderer_.settings().effective;
    if (effective.depthOfField==gfx::Quality::Off) return;
    const auto index=unsigned(shot);
    const float subject=std::array{8.2f,6.85f,5.55f,34.f,6.15f,32.f}[index];
    gfx::CameraOptics lens;
    lens.sensorHeightMetres=shot==Shot::Garage?.042f:.036f;
    lens.focalLengthMetres=lens.sensorHeightMetres/(2.f*std::tan(camera.fovDegrees*rf::pi/360.f));
    const float fNumber=std::array{3.8f,11.0f,10.5f,16.0f,5.2f,18.0f}[index];
    lens.fNumber=rf::clamp(fNumber*.55f/effective.aperture,1.35f,22.f);
    lens.shutterSeconds=std::max(1.f/8000.f,effective.motionBlurStrength/60.f);
    const float closeFocus=std::max(camera.nearPlane*2.f,lens.focalLengthMetres+.01f);
    if (effective.autoFocus) {
        const float target=std::max(closeFocus,subjectDistance>.20f?subjectDistance:subject);
        if (focusDistance_<=0.f) focusDistance_=target;
        const float currentPower=1.f/std::max(closeFocus,focusDistance_),targetPower=1.f/target;
        const float difference=std::abs(currentPower-targetPower)/std::max(currentPower,targetPower);
        const float pull=effective.focusAdaptation*(1.f+.70f*difference);
        focusDistance_=1.f/rf::mix(currentPower,targetPower,rf::dampingWeight(pull,std::clamp(dt,0.f,.20f)));
        lens.focusDistanceMetres=std::max(closeFocus,focusDistance_);
    } else {
        lens.focusDistanceMetres=std::max(closeFocus,effective.focusDistance);
    }
    camera.optics=lens;
}

void Scene::drawGarageVehicle(WorldArt& room,const gfx::Camera& camera,gfx::Environment environment,V3 pivot,
                              CarClass model,const VehicleLook& look,float rideOffset) {
    environment.contactShadows=false;
    auto& art=vehicleArt(model);
    const float distance=rf::distance(camera.position,pivot);
    const VehicleStructureView vehicleStructures(camera,aspect_);
    if (garagePreviewModel_!=model || garagePreviewRoom_!=&room || garagePreviewDetail_!=options_.geometry) {
        // Submit the selected car before presenting it. Its detail meshes are
        // resident before the draw, even when it needs multiple normal upload budgets.
        renderer_.begin(camera,environment);
        art.preloadParked(distance,options_.geometry);
        art.park(distance,look,rideOffset,options_.geometry,&vehicleStructures);
        renderer_.end();
        renderer_.resetHistory(false);
        garagePreviewModel_=model;
        garagePreviewRoom_=&room;
        garagePreviewDetail_=options_.geometry;
    }
    renderer_.begin(camera,environment);
    drawWorld(room,camera,environment.atmosphere.time,pivot);
    art.park(distance,look,rideOffset,options_.geometry,&vehicleStructures);
}

void Scene::PreviewFraming::apply(const OrbitInput& input,V3& eye,V3& target) {
    distance=std::clamp(distance*std::pow(.87f,std::clamp(input.zoom,-8.f,8.f)),.59f,1.32f);
    x=std::clamp(x-input.panX*.0075f*distance,-1.55f,1.55f);
    y=std::clamp(y+input.panY*.0075f*distance,-.65f,.85f);
    const V3 direction=rf::normalized(target-eye);
    const V3 right=rf::normalized(rf::cross(direction,{0,1,0}));
    const V3 up=rf::cross(right,direction);
    const V3 displacement=right*x+up*y;
    eye=target+(eye-target)*distance+displacement;
    target+=displacement;
}

gfx::Camera Scene::garage(float time,bool title,bool centered,const OrbitInput& input,float dt,
                          const BodyStyle& style,float rideOffset,CarClass model,std::optional<Facility> showroom,
                          std::optional<WorkshopRoom> workshop,bool headlights,const Damage* wear,const GarageSite* site) {
    constexpr V3 pivot{0,.74f,0};
    const auto role=workshop.value_or(WorkshopRoom::Performance);
    std::optional<WorkshopCameraBounds> bounds;
    if (site && site->workshopBranch()!=WorkshopBranch::Count) bounds=workshopCameraBounds(*site);
    else if (!site && !showroom && centered && !title) bounds=workshopCameraBounds(role);
    if (centered && input.dragging) {
        garageYaw_=std::remainder(garageYaw_+input.horizontal*.009f,2.f*rf::pi);
        garagePitch_=std::clamp(garagePitch_+input.vertical*.012f,garageCameraMinimum-2.03f,3.80f);
    }
    const float pan=centered?garageYaw_:title?.12f*std::sin(time*.23f):.22f*std::sin(time*.28f);
    const float approach=bounds?bounds->approachSide:-1.f;
    const V3 position=showroom?V3{-5.75f,1.86f,4.18f}:
        centered?V3{approach*4.38f,2.57f,6.43f}:title?V3{-7.4f,1.57f,4.82f}:V3{-7.46f,2.12f,4.76f};
    V3 eye=rf::rotate(position,pan)+V3{0,centered?garagePitch_:0.f,0};
    V3 target=showroom?pivot+V3{-.40f,0,.08f}:centered?pivot+V3{0,.23f,0}:
        title?V3{-.63f,.68f,-1.61f}:V3{-.64f,.70f,-1.43f};
    if (title) {
        titleOrbit_.update(input,0.f,dt);
        if (titleOrbit_.amount()>0.f) {
            const V3 offset=position-pivot;
            const float radius=rf::length(offset);
            const float elevation=std::clamp(std::asin(offset.y/radius)+titleOrbit_.pitch(),-.40f,.57f);
            const auto radial=rf::rotate(rf::normalized(V3{offset.x,0,offset.z}),titleOrbit_.yaw());
            const V3 orbitEye=pivot+radial*(radius*std::cos(elevation))+V3{0,radius*std::sin(elevation),0};
            const V3 orbitTarget=pivot+rf::rotate(target-pivot,titleOrbit_.yaw());
            eye=rf::mix(eye,orbitEye,titleOrbit_.amount());
            target=rf::mix(target,orbitTarget,titleOrbit_.amount());
        }
    }
    if (title || centered) (title?titleFraming_:garageFraming_).apply(input,eye,target);
    const float reach=bounds?keepWorkshopCameraClear(eye,target,*bounds,role,site):1.f;
    eye.y=std::max(eye.y,garageCameraMinimum);
    const float nominal=showroom?41.5f:centered?40.f:title?35.3f:33.8f;
    const float framing=std::min(69.f,std::atan(std::tan(nominal*rf::pi/360.f)/std::max(.31f,reach))*360.f/rf::pi);
    gfx::Camera camera{eye,rf::normalized(target-eye),framing,.055f,std::nullopt};
    applyLens(camera,Shot::Garage,dt,rf::dot(pivot-eye,camera.direction));
    WorldArt* room=&garage_;
    if (title) {
        if (!showcase_) showcase_=std::make_unique<WorldArt>(buildShowcase(renderer_));
        room=showcase_.get();
    } else if (showroom) {
        auto& cached=dealerRooms_[unsigned(cityLayout().facility(*showroom).tier())];
        if (!cached) cached=std::make_unique<WorldArt>(buildShowroom(renderer_,*showroom));
        room=cached.get();
    } else if (site || role!=WorkshopRoom::Performance) {
        if (site && site!=previewSite_) {
            garagePreviewRoom_=nullptr;
            for (auto& previous:siteRooms_) {
                if (!previous) continue;
                releaseWorldArt(*previous);
                previous.reset();
            }
            previewSite_=site;
        }
        auto& cached=site?siteRooms_[unsigned(role)]:workshopRooms_[unsigned(role)];
        if (!cached) {
            cached=std::make_unique<WorldArt>(buildGarage(renderer_,role,site));
            cached->indexBatches();
        }
        room=cached.get();
    }
    auto environment=room->environment;
    environment.atmosphere.time=time;
    environment.deltaSeconds=dt;
    environment.motionBlurScale=0.f;
    const VehicleLook look{carSpec(model).color,style,wear,headlights?1.f:title?.62f:0.f};
    drawGarageVehicle(*room,camera,environment,pivot,model,look,rideOffset);
    return camera;
}

void Scene::preparePreviewRoom(WorkshopRoom role) {
    if (role==WorkshopRoom::Performance) return;
    auto& cached=workshopRooms_[unsigned(role)];
    if (!cached) {
        cached=std::make_unique<WorldArt>(buildGarage(renderer_,role));
        cached->indexBatches();
    }
}

void Scene::previewGarage(const gfx::Camera& shot,V3 target,float time,float dt,CarClass model,
                          WorkshopRoom role,float headlights) {
    auto camera=shot;
    const auto reach=keepWorkshopCameraClear(camera.position,target,workshopCameraBounds(role),role,nullptr);
    if (reach<1.f) {
        camera.direction=rf::normalized(target-camera.position);
        camera.fovDegrees=std::min(69.f,std::atan(std::tan(camera.fovDegrees*rf::pi/360.f)/
            std::max(.31f,reach))*360.f/rf::pi);
    }
    applyLens(camera,Shot::Garage,dt,rf::dot(target-camera.position,camera.direction));
    preparePreviewRoom(role);
    auto* room=role==WorkshopRoom::Performance?&garage_:workshopRooms_[unsigned(role)].get();
    auto environment=room->environment;
    environment.atmosphere.time=time;
    environment.deltaSeconds=dt;
    environment.bloomScale=.66f;
    environment.motionBlurScale=0.f;
    VehicleLook look{carSpec(model).color};
    look.headlight=headlights;
    drawGarageVehicle(*room,camera,environment,{0,.80f,0},model,look,0.f);
}

} // namespace relay
