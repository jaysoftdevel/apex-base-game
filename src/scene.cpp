#include "scene.hpp"
#include "scene/vehicle_job.hpp"
#include <iostream>
#include <frontier/jobs.hpp>
#include "scene/navigation_art.hpp"

#include <algorithm>
#include <bitset>
#include <chrono>
#include <thread>
#include <future>
#include <unordered_set>

namespace relay {

using namespace scene_detail;

namespace {
Mesh makeTyreShade() {
    MeshBuilder m;
    // One feathered, rounded footprint for the undertray and tread. The
    // interior blocks light nearly uniformly. The outer ring dissolves
    // inside the physical footprint with no second silhouette.
    constexpr std::array<std::pair<float,float>,4> rings{{{.55f,1.f},{.76f,.89f},{.90f,.44f},{1.f,0.f}}};
    using Ring=std::array<gfx::Vertex,16>;
    std::array<Ring,rings.size()> contours{};
    for (unsigned i=0;i<16;++i) {
        const float a=2.f*rf::pi*float(i)/16.f;
        const float x=std::cos(a),z=std::sin(a);
        const float norm=std::sqrt(std::sqrt(x*x*x*x+z*z*z*z));
        for (unsigned r=0;r<rings.size();++r) {
            const auto [radius,alpha]=rings[r];
            contours[r][i]={{x*radius/norm,0,z*radius/norm},{0,1,0},{1,1,1,alpha},0,0};
        }
    }
    for (unsigned i=0;i<16;++i) {
        const unsigned j=(i+1)%16;
        m.triangle({},contours[0][j].p,contours[0][i].p,{1,1,1,1},{0,1,0});
        for (unsigned r=1;r<rings.size();++r)
            m.smoothQuad(contours[r-1][i],contours[r-1][j],contours[r][j],contours[r][i]);
    }
    return std::move(m.vertices);
}
Mesh makeTrafficCone() {
    constexpr float height=TrafficCone::halfHeight*2.f,base=.07f;
    constexpr Color rubber{.036f,.033f,.034f,1.f},orange{1.f,.23f,.025f,1.f},white{.97f,.96f,.86f,1.f};
    constexpr std::array heights{base,.29f,.42f,.52f,.59f,height};
    constexpr std::array colors{orange,white,orange,white,orange};
    const auto ringPoint=[&](unsigned side,float above) {
        const float angle=float(side)*2.f*rf::pi/12.f;
        const float radius=rf::mix(TrafficCone::radius*.91f,.026f,(above-base)/(height-base));
        return V3{std::cos(angle)*radius,above-TrafficCone::halfHeight,std::sin(angle)*radius};
    };
    MeshBuilder mesh;
    mesh.box(gfx::makeBeveledBox(.11f,1),{0,base*.5f-TrafficCone::halfHeight,0},{.40f,base,.40f},rubber);
    for (unsigned side=0;side<12u;++side) {
        for (std::size_t band=0;band<colors.size();++band) {
            const auto first=ringPoint(side,heights[band]),next=ringPoint(side+1u,heights[band]);
            mesh.quad(first,ringPoint(side,heights[band+1u]),ringPoint(side+1u,heights[band+1u]),next,
                colors[band],{first.x+next.x,.022f,first.z+next.z});
        }
        mesh.triangle({0,TrafficCone::halfHeight,0},ringPoint(side,height),ringPoint(side+1u,height),orange,{0,1,0});
    }
    return std::move(mesh.vertices);
}
}

Scene::Scene(gfx::Renderer& renderer,const OpenWorld& map)
    : renderer_(renderer),map_(map),drivers_(renderer) {
    garage_=buildGarage(renderer_);
    garage_.indexBatches();
    tyreShade_=renderer_.createMesh(makeTyreShade());
    markerMesh_=renderer_.createMesh(gfx::makeBeveledBox(.07f,1));
    trafficConeMesh_=renderer_.createMesh(makeTrafficCone());
    const auto annulus=[](std::span<const std::pair<float,float>> stops) {
        MeshBuilder mesh;
        constexpr unsigned steps=64;
        for (unsigned i=0;i<steps;++i) for (std::size_t j=1;j<stops.size();++j) {
            const auto vertex=[&](unsigned step,std::size_t stop) {
                const float angle=float(step)*2.f*rf::pi/float(steps);
                const auto [radius,opacity]=stops[stop];
                return gfx::Vertex{{radius*std::cos(angle),0,radius*std::sin(angle)},{0,1,0},{1,1,1,opacity},0,0};
            };
            mesh.smoothQuad(vertex(i,j-1),vertex(i+1,j-1),vertex(i+1,j),vertex(i,j));
        }
        return mesh.vertices;
    };
    constexpr float radius=FuelSite::padRadius;
    constexpr std::array<std::pair<float,float>,2> rim{{{radius-.074f,1.f},{radius,1.f}}};
    constexpr std::array<std::pair<float,float>,5> glow{{{radius-.62f,0.f},{radius-.19f,.23f},
        {radius-.04f,.43f},{radius+.17f,.18f},{radius+.49f,0.f}}};
    fuelPad_=renderer_.createMesh(annulus(rim));
    fuelHalo_=renderer_.createMesh(annulus(glow));
    signalLens_=renderer_.createMesh(gfx::makeCylinder(16));
    pedestrianBody_=renderer_.createMesh(gfx::makeBeveledBox(.17f,2));
    pedestrianHead_=renderer_.createMesh(gfx::makeSphere(12,8));
    prepareStreetWalkers();
    navigationMesh_=guideMesh(renderer_,Navigation::projectionRange);
    navigationInk_=guideInk(renderer_);
    raceLineMesh_=guideMesh(renderer_,RacingLine::displayRange);
    raceLineInk_=racingLineInk(renderer_);
    raceLineMeshData_.vertices.reserve(270);
}
VehicleArt& Scene::vehicleArt(CarClass model) {
    model=availableModel(model);
    if (!previewCars_.empty()) std::erase(previewCars_,model);
    auto& art=vehicles_.at(unsigned(model));
    if (!art) art=std::make_unique<VehicleArt>(renderer_,model);
    return *art;
}
void Scene::touchPreview(CarClass model) {
    auto entry=std::ranges::find(previewCars_,model);
    if (entry!=previewCars_.end()) std::rotate(entry,entry+1,previewCars_.end());
}
void Scene::retainPreview(CarClass model) {
    // Selected car, one neighbour on each side and a recently seen car.
    if (previewCars_.size()>=4u) {
        const auto oldest=previewCars_.front();
        previewCars_.erase(previewCars_.begin());
        vehicles_[unsigned(oldest)].reset();
    }
    previewCars_.push_back(model);
}

bool Scene::serviceVehicle(CarClass requested,VehicleUse use) {
    using namespace std::chrono;
    using Upload=jsd::RigidUpload;
    if (!vehicleJob_) return true;
    const bool wait=use==VehicleUse::Drive || use==VehicleUse::Drain;
    const bool predictive=use==VehicleUse::Predict || use==VehicleUse::Drain || use==VehicleUse::Traffic;
    const bool interleave=use==VehicleUse::Interleave || use==VehicleUse::Traffic;
    const auto deadline=steady_clock::now()+microseconds(interleave?500:wait?1500:predictive?1100:2250);
    const bool ready=vehicleJob_->service(deadline,[&](Upload::Task task) {
        if (task.kind==Upload::Kind::Stage) {
            auto slot=renderer_.tryBackgroundMeshStaging();
            // Only a required drive load may use the synchronous archive path.
            // Predictive, interleaved and live streaming must stay nonblocking.
            if (!slot && use!=VehicleUse::Drive) return false;
            task();
        } else task();
        return true;
    },wait,use==VehicleUse::Traffic);
    if (!ready) return false;
    auto completed=std::move(vehicleJob_);
    const auto index=unsigned(buildingModel_);
    try {
        auto output=completed->take();
        if (output && !vehicles_[index]) {
            // A fleet car must never evict a gallery neighbour just to be
            // removed from the preview LRU immediately after this call.
            if ((use!=VehicleUse::Drive && !interleave) || requested!=buildingModel_)
                retainPreview(buildingModel_);
            vehicles_[index]=std::move(output);
        }
    } catch (const std::exception& error) {
        // A failed prediction cannot take down a different selected car.
        // Retry and surface its normal diagnostic if selected explicitly.
        if (!predictive && requested==buildingModel_) throw;
        predictionFailed_[index]=true;
        std::clog<<"Apex Relay preview "<<carSpec(buildingModel_).name<<": "<<error.what()<<'\n';
    }
    return true;
}

bool Scene::advanceVehicle(CarClass model,VehicleUse use,std::future<jsd::SceneAsset> first) {
    model=availableModel(model);
    auto& art=vehicles_[unsigned(model)];
    const bool predict=use==VehicleUse::Predict || use==VehicleUse::Traffic;
    if (!art) {
        if (vehicleJob_ && buildingModel_!=model) vehicleJob_->cancel();
        if (!vehicleJob_) {
            buildingModel_=model;
            try {
                vehicleJob_=std::make_unique<scene_detail::VehicleJob<VehicleArt>>(
                    [this,model,first=std::move(first)]() mutable {
                        // This future can still be reading a packed vehicle when
                        // shader startup is fast. Only the worker may wait for it.
                        auto asset=first.valid()?first.get():VehicleArt::prepareAsset(model);
                        jsd::RigidUpload::checkpoint();
                        return std::make_unique<VehicleArt>(renderer_,model,std::move(asset));
                    });
            } catch (const std::system_error&) {
                if (predict) { predictionFailed_[unsigned(model)]=true; return false; }
                vehicleArt(model); // Single-thread fallback on thread exhaustion.
            }
        }
        serviceVehicle(model,use);
    }
    if (!art) return false;
    if (use==VehicleUse::Drive || use==VehicleUse::Interleave || use==VehicleUse::Traffic) std::erase(previewCars_,model);
    else if (!predict) touchPreview(model);
    return true;
}

void Scene::startGarage(OpeningCar first) {
    advanceVehicle(first.model,VehicleUse::Preview,std::move(first.asset));
}

bool Scene::streamLoadingCar(CarClass model) {
    return advanceVehicle(model,VehicleUse::Preview);
}

bool Scene::streamGarage(CarClass model,std::span<const CarClass> order,int direction) {
    model=availableModel(model);
    if (!advanceVehicle(model,VehicleUse::Preview)) return false;
    const auto here=std::ranges::find(order,model);
    if (here!=order.end() && order.size()>1u) {
        const auto index=std::size_t(here-order.begin());
        for (const int step:{direction,-direction}) {
            const auto neighbour=order[(index+(step<0?order.size()-1u:1u))%order.size()];
            if (vehicles_[unsigned(neighbour)] || predictionFailed_[unsigned(neighbour)]) continue;
            advanceVehicle(neighbour,VehicleUse::Predict);
            return true;
        }
    }
    if (vehicleJob_) {
        vehicleJob_->cancel();
        serviceVehicle(model,VehicleUse::Predict);
    }
    return true;
}

std::vector<CarClass> Scene::pendingDrivingVehicles(const Race& race,bool exactFleet) {
    std::bitset<carModelCount> missingModels;
    const auto queue=[&](CarClass model) {
        model=availableModel(model);
        const auto index=unsigned(model);
        if (!vehicles_.at(index)) missingModels.set(index);
        else std::erase(previewCars_,model);
    };
    for (const auto& racer:race.racers) queue(racer.vehicle.model);
    if (exactFleet) {
        // Reference captures without a loading callback require the original
        // fleet before begin(). Never synchronously decode from a draw.
        if (race.openWorld() || (city_ && !city_->parkingBays.empty()))
            for (auto model:AmbientTraffic::parkingModels()) queue(model);
        if (race.openWorld()) {
            if (!race.racers.empty())
                for (auto model:AmbientTraffic::visitingModels(race.racers.front().vehicle.model)) queue(model);
            for (unsigned i=unsigned(CarClass::GritlineLorry);i<carModelCount;++i)
                if (installedTraffic(CarClass(i))) queue(CarClass(i));
        }
    } else if (!race.racers.empty()) {
        const bool moving=race.openWorld() && race.trafficEnabled();
        const bool parking=(city_ && !city_->parkingBays.empty()) || !race.parkedTraffic().cars.empty();
        const auto player=availableModel(race.racers.front().vehicle.model);
        const auto reserve=TrafficStream::representatives(player,moving,parking);
        for (const auto model:reserve) if (model) queue(*model);
        // A restored race can already contain actors. Keep their real
        // models if they can appear in the initial camera neighbourhood.
        const auto origin=race.racers.front().vehicle.state.position;
        for (const auto& actor:race.traffic())
            if (rf::flatDistance(origin,actor.vehicle.state.position)<60.f) queue(actor.vehicle.model);
        const auto& parked=race.parkedTraffic();
        const auto nearbyParking=[&](const rf::VisibilityBounds& b) { return b.distanceSquared(origin)<35.f*35.f; };
        parked.visibility.query(nearbyParking,[&](unsigned index,const rf::VisibilityBounds& b) {
            if (nearbyParking(b)) queue(parked.cars[index].model);
        });
    }
    std::vector<CarClass> models;
    models.reserve(missingModels.count());
    if (!race.racers.empty()) {
        const auto player=availableModel(race.racers.front().vehicle.model);
        if (missingModels.test(unsigned(player))) {
            models.push_back(player);
            missingModels.reset(unsigned(player));
        }
    }
    for (unsigned index=0;index<carModelCount;++index)
        if (missingModels.test(index)) models.push_back(CarClass(index));
    return models;
}

void Scene::startTrafficNetwork(const Race& race) {
    // The immutable lane graph and bus paths depend on the layout only.
    // The task owns no Race, Scene, or renderer references, even on Esc.
    if (trafficPrepared_ || trafficNetwork_.valid() || !race.openWorld() || !race.trafficEnabled()) return;
    trafficNetwork_=std::async(std::launch::async|std::launch::deferred,[]{ AmbientTraffic::prepareNetwork(); });
}

bool Scene::stepDrivingVehicle(CarClass model) {
    // Use the existing single worker and poll for available uploads.
    return advanceVehicle(model,VehicleUse::Interleave);
}

void Scene::prepareDrivingVehicles(const Race& race,const LoadingProgress& loading) {
    // Reconcile after city preparation, including a possible in-flight car.
    const auto models=pendingDrivingVehicles(race,!loading);
    const bool prepareTraffic=race.openWorld() && race.trafficEnabled() && !trafficPrepared_;
    const bool preparePlayer=!race.racers.empty() && options_.geometry>0u;
    const auto total=models.size()+std::size_t(prepareTraffic)+std::size_t(preparePlayer);
    std::size_t completed=0;
    const auto report=[&](std::string_view phase) {
        if (loading) loading(phase,float(completed)/float(std::max<std::size_t>(total,1)));
    };
    const auto threads=rf::availableHardwareThreads();
    if (prepareTraffic && loading && threads>=3u) startTrafficNetwork(race);

    for (const auto model:models) {
        report("Preparing vehicle models");
        if (loading) {
            while (!advanceVehicle(model,VehicleUse::Drive)) report("Preparing vehicle models");
        } else vehicleArt(model);
        ++completed;
    }
    if (vehicleJob_) {
        vehicleJob_->cancel();
        while (!serviceVehicle(buildingModel_,VehicleUse::Drain)) report("Preparing vehicle models");
    }
    if (preparePlayer) {
        report("Preparing player car geometry");
        auto& art=vehicleArt(race.racers.front().vehicle.model);
        if (!loading) art.preloadParked(0.f,options_.geometry);
        else art.requestParked(0.f,options_.geometry);
        ++completed;
    }
    if (prepareTraffic) {
        report("Preparing city traffic");
        if (loading || trafficNetwork_.valid()) {
            startTrafficNetwork(race);
            while (trafficNetwork_.wait_for(std::chrono::milliseconds(1))==std::future_status::timeout)
                report("Preparing city traffic");
            trafficNetwork_.get();
        } else AmbientTraffic::prepareNetwork();
        trafficPrepared_=true;
        ++completed;
    }
    if (total) report("Ready to drive");
    // Install only on success. A cancelled load can resume another race.
    trafficStream_.cut();
    trafficStream_.enabled=bool(loading) && !race.racers.empty();
    if (trafficStream_.enabled)
        trafficStream_.resident=TrafficStream::representatives(availableModel(race.racers.front().vehicle.model),
            race.openWorld() && race.trafficEnabled(),(city_ && !city_->parkingBays.empty()) || !race.parkedTraffic().cars.empty());
}

void Scene::streamTraffic() {
    if (!trafficStream_.enabled) return;
    // At most one non-waiting service slice, before renderer.begin().
    // Finish an existing upload rather than cancelling it every time
    // a closer car briefly wins the ranking.
    if (vehicleJob_) serviceVehicle(buildingModel_,VehicleUse::Traffic);
    else if (const auto model=trafficStream_.next) advanceVehicle(*model,VehicleUse::Traffic);
    trafficStream_.begin();
}

VehicleArt& Scene::trafficArt(CarClass model,std::uint64_t id,float distance,bool visible,float rank,Mat4& pose) {
    // Diagnostic renders without a loading callback always use the source GLB.
    if (!trafficStream_.enabled) return vehicleArt(model);
    model=availableModel(model);
    auto& exact=vehicles_[unsigned(model)];
    if (!exact && (visible || distance<80.f) && !predictionFailed_[unsigned(model)])
        trafficStream_.request(model,rank);
    if (!trafficStream_.useStandIn(bool(exact),id,distance,visible)) return vehicleArt(model);
    const auto standIn=trafficStream_.resident[TrafficStream::role(model)];
    // Defensive fallback for callers that change the fleet without preparing it.
    if (!standIn || !vehicles_[unsigned(*standIn)]) return vehicleArt(model);
    pose=TrafficStream::fit(pose,carSpec(model),carSpec(*standIn));
    return *vehicles_[unsigned(*standIn)];
}
void Scene::releaseWorldArt(const WorldArt& world) {
        std::unordered_set<unsigned> meshes, textures;
        for (const auto material:world.virtualMaterials) renderer_.destroyVirtualTexture(material);
        for (const auto mesh:world.preparedMeshes)
            if (mesh.value && meshes.insert(mesh.value).second) renderer_.destroyMesh(mesh);
        for (const auto texture:world.preparedTextures) {
            textures.insert(texture.value);
            renderer_.destroyTexture(texture);
        }
        for (const auto& part:world.batches) {
            for (const auto mesh:{part.mesh,part.coarse})
                if (mesh.value && meshes.insert(mesh.value).second) renderer_.destroyMesh(mesh);
            for (const auto texture:{part.material.albedoTexture,part.material.normalTexture,
                                      part.material.ormTexture,part.material.emissiveTexture})
                if (texture.value && textures.insert(texture.value).second) renderer_.destroyTexture(texture);
        }
        if (world.environment.image.value) renderer_.destroyEnvironment(world.environment.image);
        if (world.sunset.value) renderer_.destroyEnvironment(world.sunset);
}
Scene::~Scene() {
    vehicleJob_.reset();
    if (tyreShade_.value) renderer_.destroyMesh(tyreShade_);
    if (markerMesh_.value) renderer_.destroyMesh(markerMesh_);
    renderer_.destroyMesh(trafficConeMesh_);
    for (const auto& event:eventMarkers_) {
        if (event.ring.value) renderer_.destroyMesh(event.ring);
        if (event.halo.value) renderer_.destroyMesh(event.halo);
    }
    renderer_.destroyMesh(fuelPad_);
    renderer_.destroyMesh(fuelHalo_);
    if (signalLens_.value) renderer_.destroyMesh(signalLens_);
    renderer_.destroyMesh(pedestrianBody_);
    renderer_.destroyMesh(pedestrianHead_);
    for (const auto mesh:streetWalkers_) renderer_.destroyMesh(mesh);
    renderer_.destroyMesh(raceLineMesh_);
    renderer_.destroyTexture(raceLineInk_);
    renderer_.destroyMesh(navigationMesh_);
    renderer_.destroyTexture(navigationInk_);
    releaseWorldArt(garage_);
    if (showcase_) releaseWorldArt(*showcase_);
    for (const auto& room:workshopRooms_) if (room) releaseWorldArt(*room);
    for (const auto& room:siteRooms_) if (room) releaseWorldArt(*room);
    for (const auto& room:dealerRooms_) if (room) releaseWorldArt(*room);
    if (city_) {
        renderer_.setReflectionGeometry({});
        releaseWorldArt(*city_);
    }
}
void Scene::prepare(const LoadingProgress& loading,std::optional<V3> start,
                    std::unique_ptr<CityBuild> preloaded,V3 preloadOrigin) {
    if (!city_) {
        const auto origin=start.value_or(map_.event(Venue::River).position);
        LoadingProgress sceneryProgress;
        if (loading) sceneryProgress=[&](std::string_view phase,float completion) {
            if (completion<1.f) loading(phase,completion*.96f);
        };
        if (preloaded) {
            cityBuild_=std::move(preloaded);
            if (rf::flatDistance(origin,preloadOrigin)>.01f) {
                LoadingProgress districtProgress;
                if (loading) districtProgress=[&](std::string_view phase,float completion) {
                    if (completion<1.f) loading(phase,.90f+.06f*completion);
                };
                cityBuild_->warm(origin,CityBuild::entryRadius,districtProgress);
            }
        } else cityBuild_=std::make_unique<CityBuild>(renderer_,map_,origin,sceneryProgress);
        city_=&cityBuild_->world();
        cityStreamEye_=cityStreamAhead_=origin;
        cityViewNeedsPrime_=true;
        if (loading) loading("Preparing city reflections",.96f);
        renderer_.setReflectionGeometry(city_->reflectionBoxes);
        if (loading) loading("Preparing race markers",.98f);
        const auto ring=[&](V3 center,std::span<const std::pair<float,float>> profile) {
            MeshBuilder strip;
            constexpr unsigned steps=64;
            const auto vertex=[&](unsigned step,std::size_t edge) {
                const auto [radius,alpha]=profile[edge];
                const float angle=2.f*rf::pi*float(step%steps)/steps;
                auto p=center+V3{radius*std::cos(angle),0,radius*std::sin(angle)};
                p.y=cityCameraSurface(p)+.074f;
                return gfx::Vertex{p,{0,1,0},{1,1,1,alpha},0,0};
            };
            for (unsigned i=0;i<steps;++i) for (std::size_t j=1;j<profile.size();++j)
                strip.smoothQuad(vertex(i,j-1),vertex(i+1,j-1),vertex(i+1,j),vertex(i,j));
            return renderer_.createMesh(strip.vertices);
        };
        constexpr std::array<std::pair<float,float>,2> core{{{5.06f,1.f},{5.26f,1.f}}};
        constexpr std::array<std::pair<float,float>,5> glow{{{4.38f,0.f},{4.97f,.38f},{5.16f,.84f},{5.41f,.42f},{6.09f,0.f}}};
        for (const auto& event:map_.events())
            eventMarkers_[unsigned(event.venue)]={ring(event.position,core),ring(event.position,glow)};
    }
}

void Scene::warmCity(V3 center,float radius,const LoadingProgress& loading) {
    if (!cityBuild_) return;
    cityBuild_->warm(center,radius,loading);
    cityViewNeedsPrime_=true;
}

bool Scene::preloadDrivingView(const Race& drive,RaceEffects& effects,CameraView view,
                              std::optional<CareerCharacter> character,const LoadingProgress& loading) {
    cameraCut();
    ViewWarmup warmup;
    // Short, time-limited uploads can need more passes than the old byte-only
    // budget. The no-progress guard still applies to every pass.
    const unsigned maxSlices=loading?768u:192u;
    for (unsigned slice=0;slice<maxSlices;++slice) {
        if (loading && slice==0u) loading("Loading visible textures",0.f);
        race(drive,effects,view,1.f,0.f,{},nullptr,false,nullptr,character,true);
        renderer_.preloadSceneResources(bool(loading));
        const auto uploads=renderer_.statistics();
        const unsigned missing=missingProfiledCityMeshes();
        const bool preparing=uploads.texturePreparedPending || uploads.copyMipInFlightTextures;
        const auto state=warmup.step(missing,uploads.pendingVisibleTextures,uploads.meshUploadBytes!=0,
                                     uploads.mipUploadBytes!=0,preparing);
        if (state==ViewWarmup::State::Ready) {
            // Uploads and subsequent scene draws share queue ordering. Only
            // offline callers need the queue drained before returning.
            if (!loading) renderer_.waitForGpu();
            return true;
        }
        if (state==ViewWarmup::State::Stalled) return false;
        if (loading) loading(missing?"Loading road and bridge geometry":"Loading visible textures",warmup.progress);
        if (!uploads.mipUploadBytes && !uploads.meshUploadBytes && preparing)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

void Scene::streamCity(float dt) {
    if (!cityBuild_ || !cityBuild_->pendingClusters()) return;
    // Keep resident coverage and defer detail when the archive worker is full.
    auto staging=renderer_.tryBackgroundMeshStaging();
    if (!staging) return;
    const auto ahead=roadReadAhead_.speed>0.f?std::span<const V3>(roadReadAhead_.points):
        std::span<const V3>(&cityStreamAhead_,1);
    const auto& turns=roadReadAhead_.junctions;
    cityBuild_->advance(cityStreamEye_,ahead,cityStreamGuard_?&*cityStreamGuard_:nullptr,dt,
                        std::span(turns.exits).first(turns.count),roadReadAhead_.speed);
}

unsigned Scene::missingProfiledCityMeshes() const {
    return static_cast<unsigned>(std::ranges::count_if(profiledCityMeshes_,[&](gfx::MeshId mesh) {
        return !renderer_.meshResident(mesh);
    }));
}

void Scene::cameraCut() {
    trafficStream_.cut();
    lastLoadingShot_=~0u;
    orbit_={};
    garagePreviewModel_.reset();
    resetCameraTracking();
}
void Scene::resetCameraTracking() {
    cut_=true;
    nitrousView_=nitrousLag_=0.f;
    steamBudget_.reset();
    runtimeBudget_.reset();
    focusDistance_=0.f;
    cameraClearance_=1.f;
    roadReadAhead_={};
    cityStreamGuard_.reset();
    renderer_.resetHistory(false);
}

} // namespace relay
