#include "scene.hpp"
#include "body_aim.hpp"
#include "driving_optics.hpp"
#include "loading_cinema.hpp"
#include "vehicle_contacts.hpp"
#include "draw_helpers.hpp"
#include "view_bounds.hpp"
#include "scenery/workshop_interiors.hpp"

namespace relay {

using namespace scene_detail;

namespace {
// Practical lighting around the existing gallery. Keep the centre clear for
// the moving camera. Reuse a resident bevel mesh and one light per wall.
void galleryLighting(gfx::Renderer& renderer,gfx::MeshId block,const gfx::Camera& lens) {
    constexpr Color daylight{.62f,.84f,1.f,1.f},gold{1.f,.64f,.35f,1.f},lime{.76f,1.f,.12f,1.f};
    for (unsigned index=0;index<4;++index) {
        const auto angle=float(index)*rf::pi*.5f;
        const auto normal=rf::rotate({0,0,1},angle);
        const auto centre=normal*(-12.19f);
        const auto frame=objectBasis(centre,angle);
        const auto color=index==0 || index==3?daylight:gold;
        gfx::Light wash{centre+V3{0.f,2.1f,0.f}+normal*1.07f,5.75f,color,5.2f};
        wash.sourceSpan=rf::rotate({2.95f,0,0},angle);
        wash.sourceCrossSpan={0,.36f,0};
        wash.stableDirectLighting=true;
        renderer.light(wash);
        // Off-camera strips still light the set, but need no geometry submission.
        if (rf::dot(lens.direction,centre-lens.position)<-6.f) continue;
        std::uint64_t id=(1ull<<44)+64u*index;
        const auto trim=[&](V3 p,V3 size,Color tint,float emission,float tilt=0.f,bool matte=false) {
            gfx::Material mat{tint};
            mat.castShadow=mat.castLocalShadow=false;
            mat.roughness=matte?.91f:.34f;
            mat.metallic=emission==0.f && !matte?.72f:0.f;
            mat.emissive=colored(tint,emission);
            const rf::Quat q{0,0,std::sin(tilt*.5f),std::cos(tilt*.5f)};
            submit(renderer,block,mat,frame*rf::compose(p,q,size),id++,false);
        };
        constexpr Color gunmetal{.14f,.18f,.22f,1.f};
        trim({0,.165f,0},{16.2f,.34f,.23f},gunmetal,0.f);
        trim({0,.328f,.126f},{16.1f,.024f,.025f},color,.88f);
        for (const float side:{-1.f,1.f}) {
            trim({side*6.9f,3.04f,0},{.40f,5.97f,.29f},gunmetal,0.f);
            trim({side*6.9f,2.70f,.16f},{.071f,4.67f,.052f},color,1.65f);
            trim({side*4.29f,3.74f,.067f},{4.70f,.042f,.045f},color,1.27f);
        }
        if (index%2u==0u) {
            // Three inset slashes repeat the loading strip's identity.
            trim({0,2.64f,.04f},{3.74f,2.48f,.17f},{.021f,.034f,.046f,1.f},0.f,0.f,true);
            for (float x:{-.53f,0.f,.53f})
                trim({x,2.64f,.156f},{.216f,1.55f,.08f},lime,.94f,-.35f);
        }
    }
}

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
    lens.defocusScale=scene_detail::gameDefocusScale;
    lens.sensorHeightMetres=shot==Shot::Garage?.042f:.036f;
    lens.focalLengthMetres=lens.sensorHeightMetres/(2.f*std::tan(camera.fovDegrees*rf::pi/360.f));
    const float fNumber=std::array{3.8f,11.0f,10.5f,16.0f,5.2f,18.0f}[index];
    lens.fNumber=rf::clamp(fNumber*.55f/effective.aperture,1.35f,22.f);
    lens.shutterSeconds=std::max(1.f/8000.f,effective.motionBlurStrength/60.f);
    const float closeFocus=std::max(camera.nearPlane*2.f,lens.focalLengthMetres+.01f);
    if (effective.autoFocus) {
        if (shot!=Shot::Garage && shot!=Shot::Orbit) {
            // Reserve the near field for the car, traffic and signs. Only
            // an automatic driving lens gets the distant atmospheric floor.
            lens.distanceBlurPixels=std::array{0.f,1.55f,1.9f,2.25f,2.65f}[unsigned(effective.depthOfField)];
        }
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
                              CarClass model,const VehicleLook& look,float rideOffset,bool cinema,bool livePreview) {
    const unsigned detail=cinema?3u:bodyCamera_.shot==BodyShot::Normal?options_.geometry:
        std::max(1u,unsigned(options_.geometry));
    environment.contactShadows=cinema && options_.geometry>0;
    // Never draw the old vehicle with the new selection's paint or stats.
    // The complete lower LOD is ready as soon as the worker publishes art.
    auto* art=livePreview?vehicles_.at(unsigned(availableModel(model))).get():&vehicleArt(model);
    const float distance=rf::distance(camera.position,pivot);
    const VehicleStructureView vehicleStructures(camera,aspect_);
    renderer_.begin(camera,environment);
    if (garagePreviewModel_!=model || garagePreviewRoom_!=&room || garagePreviewDetail_!=detail) {
        // Offline stills need the full model immediately. Interactive frames
        // use VehicleArt::draw's normal all-or-nothing LOD promotion.
        if (!livePreview) art->preloadParked(distance,detail);
        if (garagePreviewModel_ || garagePreviewRoom_!=&room || art)
            renderer_.resetHistory(false);
        if (art) garagePreviewModel_=model;
        else garagePreviewModel_.reset();
        garagePreviewRoom_=&room;
        garagePreviewDetail_=detail;
    }
    drawWorld(room,camera,ViewBounds(camera,aspect_),environment.atmosphere.time,pivot,nullptr,cinema?.64f:1.f);
    if (!sceneSprites_.empty()) renderer_.particles(sceneSprites_);
    if (cinema) {
        const auto& spec=carSpec(model);
        if (&room==showcase_.get()) galleryLighting(renderer_,markerMesh_,camera);
        if (art) {
            const auto pose=rf::compose({0,spec.ride+rideOffset,spec.massCenter()});
            std::array<Wheel,4> tires{};
            for (unsigned j=0;j<tires.size();++j) {
                auto& wheel=tires[j];
                wheel.grounded=true;
                wheel.normal={0,1,0};
                wheel.contactBlend=1.f;
                wheel.springLength=spec.ride+rideOffset+wheelMountHeight-spec.radius(j<2);
                wheel.contact=rf::transformPoint(pose,spec.wheelMount(j));
                wheel.contact.y=0.f;
            }
            vehicleContacts(spec,pose,tires,*look.damage,tyreShade_,1ull<<42,1.f,.88f,
                [&](const gfx::Draw& draw){renderer_.submit(draw);},1.f,.008f);
        }
        // Long, diffused emitters carve out the sill and the opposite roof line.
        // Lighting is anchored to the room so reflections move with the lens.
        for (const float side:{-1.f,1.f}) {
            gfx::Light softbox{{side*2.9f,side<0.f?2.45f:1.55f,-.35f},5.7f,
                side<0.f?Color{.55f,.81f,1.f,1.f}:Color{1.f,.69f,.42f,1.f},3.4f};
            softbox.sourceRadiusMetres=.26f;
            softbox.sourceSpan={0,0,1.8f};
            softbox.sourceCrossSpan={0,.18f,0};
            softbox.stableDirectLighting=true;
            renderer_.light(softbox);
        }
        // Broad overhead key and a smaller kicker on the far bumper.
        gfx::Light key{{-1.42f,4.14f,-.21f},6.6f,{.88f,.95f,1.f,1.f},3.05f};
        key.sourceSpan={1.8f,0,0};
        key.sourceCrossSpan={0,0,.62f};
        key.stableDirectLighting=true;
        renderer_.light(key);
        gfx::Light rim{{.52f,1.9f,camera.position.z>0.f?-3.52f:3.52f},5.f,{1.f,.76f,.48f,1.f},3.45f};
        rim.sourceSpan={1.24f,0,0};
        rim.stableDirectLighting=true;
        renderer_.light(rim);
    }
    if (art) art->park(distance,look,rideOffset,detail,&vehicleStructures);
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
                          std::optional<WorkshopRoom> workshop,bool headlights,const Damage* wear,const GarageSite* site,bool livePreview,
                          BodyFocus inspection) {
    constexpr V3 pivot{0,.74f,0};
    const auto role=workshop.value_or(WorkshopRoom::Performance);
    std::optional<WorkshopCameraBounds> bounds;
    if (site && site->workshopBranch()!=WorkshopBranch::Count) bounds=workshopCameraBounds(*site);
    else if (!site && !showroom && centered && !title) bounds=workshopCameraBounds(role);
    const bool inspecting=centered && inspection.shot!=BodyShot::Normal;
    auto& view=bodyCamera_;
    if (view.shot!=inspection.shot) {
        view={};
        view.shot=inspection.shot;
        focusDistance_=0.f;
        renderer_.resetHistory(false);
    }
    if (centered && !inspecting && input.dragging) {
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
    V3 subject=pivot;
    float nominal=showroom?41.5f:centered?40.f:title?35.3f:33.8f;
    if (inspecting) {
        if (view.style!=style) {
            // Coverage changes as pieces are tried on or compared to stock.
            renderer_.resetHistory(false);
            view.style=style;
        }
        const auto shot=inspection.shot;
        const bool whole=shot==BodyShot::FullFront || shot==BodyShot::FullRear;
        if (input.dragging) {
            view.turn+=input.horizontal*.008f;
            view.turn=whole?std::remainder(view.turn,2.f*rf::pi):std::clamp(view.turn,-.78f,.78f);
            view.tilt=std::clamp(view.tilt+input.vertical*.006f,-.55f,.80f);
        }
        view.scale=std::clamp(view.scale*std::pow(.87f,std::clamp(input.zoom,-8.f,8.f)),.54f,1.8f);
        view.x=std::clamp(view.x-input.panX*.0035f*view.scale,-1.2f,1.2f);
        view.y=std::clamp(view.y+input.panY*.0035f*view.scale,-.55f,.85f);
        const auto part=bodyShotPart(shot);
        // Keep proposed bounds when comparing against the installed style.
        const auto measured=part==BodyPart::Count || part==BodyPart::Rims || part==BodyPart::Tint?
            std::optional<BodyPackBounds>{}:bodyPackBounds(model,part,inspection.option?inspection.option:1u);
        auto aim=bodyAim(carSpec(model),shot,approach,rideOffset,measured);
        if (bounds) aim=workshopAim(aim,aspect_,[&](V3 candidate,V3 focus) {
            return keepWorkshopCameraClear(candidate,focus,*bounds,role,site);
        });
        const auto framed=inspectionView(aim,aspect_,view.turn,view.tilt,view.scale,view.x,view.y);
        subject=aim.center;
        target=framed.target;
        eye=framed.eye;
        nominal=framed.fov;
    } else if (title || centered) (title?titleFraming_:garageFraming_).apply(input,eye,target);
    const float reach=bounds?keepWorkshopCameraClear(eye,target,*bounds,role,site):1.f;
    eye.y=std::max(eye.y,garageCameraMinimum);
    const float framing=std::min(69.f,std::atan(std::tan(nominal*rf::pi/360.f)/std::max(.31f,reach))*360.f/rf::pi);
    gfx::Camera camera{eye,rf::normalized(target-eye),framing,.055f,std::nullopt};
    applyLens(camera,Shot::Garage,dt,rf::dot(subject-eye,camera.direction));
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
    drawGarageVehicle(*room,camera,environment,pivot,model,look,rideOffset,false,livePreview);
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

void Scene::loadingShot(const LoadingCar& car,float seconds,bool livePreview) {
    // All shots use the active viewport, the selected vehicle mesh and the
    // normal HDR scene path. The bay meshes and GPU materials stay resident.
    struct Path { V3 from,to; float wide,tight; bool gallery; };
    static constexpr std::array paths{
        Path{{-5.62f,1.58f,5.73f},{-6.25f,1.15f,3.64f},34.2f,26.8f,true},
        Path{{-5.12f,2.38f,-6.12f},{-4.01f,1.24f,-5.7f},33.4f,25.8f,false},
        Path{{7.32f,1.03f,1.84f},{5.84f,1.57f,3.35f},33.2f,28.2f,true}
    };
    const auto shot=LoadingShot::at(seconds);
    const auto& path=paths[shot.index];
    const bool cut=lastLoadingShot_!=shot.index || seconds<lastLoadingTime_;
    const float dt=cut?1.f/30.f:std::clamp(seconds-lastLoadingTime_,.001f,.1f);
    if (cut) {
        renderer_.resetHistory(false);
        focusDistance_=0.f;
    }
    lastLoadingShot_=shot.index;
    lastLoadingTime_=seconds;
    const auto& spec=carSpec(car.model);
    V3 pivot{0,spec.height*.475f+car.setup.rideOffset,0};
    V3 eye=rf::mix(path.from,path.to,shot.phase);
    float reach=1.f;
    WorldArt* room=&garage_;
    if (path.gallery) {
        if (!showcase_) showcase_=std::make_unique<WorldArt>(buildShowcase(renderer_));
        room=showcase_.get();
    } else {
        reach=keepWorkshopCameraClear(eye,pivot,workshopCameraBounds(WorkshopRoom::Performance),
                                      WorkshopRoom::Performance,nullptr);
    }
    // Fit the widest silhouette into narrow viewports without stretching it.
    const float scale=std::max({.91f,spec.length/4.64f,spec.width/2.05f,spec.height/1.76f});
    const float fit=std::max(1.f,(16.f/9.f)/std::max(aspect_,.4f))*scale/std::max(reach,.35f);
    const float focal=rf::mix(path.wide,path.tight,shot.phase);
    const float fov=std::min(108.f,std::atan(std::tan(focal*rf::pi/360.f)*fit)*360.f/rf::pi);
    gfx::Camera camera{eye,rf::normalized(pivot-eye),fov,.055f,std::nullopt};
    applyLens(camera,Shot::Garage,dt,rf::distance(eye,pivot));
    auto env=room->environment;
    env.atmosphere.time=seconds;
    // Keep detail on metallic panels and near-white wheels under the strip lights.
    env.exposureBiasEV-=path.gallery?.62f:.78f;
    env.bloomScale=path.gallery?.68f:.57f;
    env.deltaSeconds=dt;
    env.motionBlurScale=0.f;
    // Stationary showcase. A nonzero preview brake also switches on the
    // full brake projectors and obscures the running light signature.
    VehicleLook look{car.paint,car.style,&car.damage,.83f,0.f,car.wetness,car.dirt};
    look.stableShadow=true;
    look.spoilerDeployment=car.spoiler;
    drawGarageVehicle(*room,camera,env,pivot,car.model,look,car.setup.rideOffset,true,livePreview);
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
