#include "scene.hpp"
#include "scene/asset_pipeline.hpp"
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
    auto& art=vehicles_.at(unsigned(model));
    if (!art) art=std::make_unique<VehicleArt>(renderer_,model);
    return *art;
}
void Scene::prepareDrivingVehicles(const Race& race,const LoadingProgress& loading) {
    // Construct the current field and the spawn fleet before their first visible frame.
    // Only the player's finest LOD is made resident here; traffic still streams it near the camera.
    std::bitset<carModelCount> missingModels;
    const auto queue=[&](CarClass model) {
        model=availableModel(model);
        const auto index=unsigned(model);
        if (!vehicles_.at(index)) missingModels.set(index);
    };
    for (const auto& racer:race.racers) queue(racer.vehicle.model);
    if (race.openWorld() || (city_ && !city_->parkingBays.empty()))
        for (const auto model:AmbientTraffic::parkingModels()) queue(model);

    if (race.openWorld()) {
        for (unsigned i=unsigned(CarClass::GritlineLorry);i<carModelCount;++i)
            if (installedTraffic(CarClass(i))) queue(CarClass(i));
    }
    const bool prepareTraffic=race.openWorld() && !trafficPrepared_;
    const bool preparePlayer=!race.racers.empty() && options_.geometry>0u;
    const auto total=missingModels.count()+std::size_t(prepareTraffic)+std::size_t(preparePlayer);
    std::size_t completed=0;
    const auto report=[&](std::string_view phase) {
        if (loading) loading(phase,float(completed)/float(total));
    };
    const auto threads=rf::availableHardwareThreads();
    std::future<void> network;
    if (prepareTraffic && loading && threads>=3u)
        network=std::async(std::launch::async|std::launch::deferred,[]{ AmbientTraffic::prepareNetwork(); });

    // The loading scene may itself need the selected car. Keep it on the
    // owner thread and leave asset preparation for the other cars to a worker.
    std::array<CarClass,carModelCount> pending{};
    std::size_t count=0;
    for (unsigned index=0;index<carModelCount;++index) {
        if (!missingModels.test(index)) continue;
        const auto model=static_cast<CarClass>(index);
        if (!loading || (!race.racers.empty() && model==availableModel(race.racers.front().vehicle.model))) {
            report("Preparing vehicle models");
            vehicleArt(model);
            ++completed;
        } else pending[count++]=model;
    }
    const auto allowOverlap=[&](const jsd::SceneAsset& asset) {
        if (threads<2u) return false;
        // Bound the *additional* in-flight memory by the size of the
        // current model. An unusually large decode always installs alone.
        std::size_t bytes=0;
        for (const auto& image:asset.images) bytes+=image.rgba.capacity();
        for (const auto& mesh:asset.meshes)
            bytes+=mesh.vertices.capacity()*sizeof(gfx::Vertex)+mesh.indices.capacity()*sizeof(unsigned)+
                mesh.weights.capacity()*sizeof(jsd::SkinWeight);
        return bytes<=48u*1024u*1024u;
    };
    prepareInOrder(std::span<const CarClass>(pending.data(),count),
        [](CarClass model){ return VehicleArt::prepareAsset(model); },
        [&](CarClass model,jsd::SceneAsset asset) {
            auto& slot=vehicles_.at(unsigned(model));
            if (!slot) slot=std::make_unique<VehicleArt>(renderer_,model,std::move(asset));
            ++completed;
        },allowOverlap,[&]{ report("Preparing vehicle models"); });
    if (preparePlayer) {
        report("Preparing player car geometry");
        vehicleArt(race.racers.front().vehicle.model).preloadParked(0.f,options_.geometry);
        ++completed;
    }
    if (prepareTraffic) {
        report("Preparing city traffic");
        if (loading) {
            if (!network.valid())
                network=std::async(std::launch::async|std::launch::deferred,[]{ AmbientTraffic::prepareNetwork(); });
            while (network.wait_for(std::chrono::milliseconds(3))==std::future_status::timeout)
                report("Preparing city traffic");
            network.get();
        } else AmbientTraffic::prepareNetwork();
        trafficPrepared_=true;
        ++completed;
    }
    if (total) report("Ready to drive");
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
                cityBuild_->warm(origin,173.f,districtProgress);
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
    constexpr unsigned maxSlices=192u;
    for (unsigned slice=0;slice<maxSlices;++slice) {
        if (loading && slice==0u) loading("Loading visible textures",0.f);
        race(drive,effects,view,1.f,0.f,{},nullptr,false,nullptr,character,true);
        renderer_.preloadSceneResources();
        const auto uploads=renderer_.statistics();
        const unsigned missing=missingProfiledCityMeshes();
        const auto state=warmup.step(missing,uploads.pendingVisibleTextures,uploads.meshUploadBytes!=0,
                                     uploads.mipUploadBytes!=0,uploads.texturePreparedPending);
        if (state==ViewWarmup::State::Ready) {
            renderer_.waitForGpu();
            return true;
        }
        if (state==ViewWarmup::State::Stalled) return false;
        if (loading) loading(missing?"Loading road and bridge geometry":"Loading visible textures",warmup.progress);
        if (!uploads.mipUploadBytes && !uploads.meshUploadBytes && uploads.texturePreparedPending)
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
    lastLoadingShot_=~0u;
    orbit_={};
    garagePreviewModel_.reset();
    resetCameraTracking();
}
void Scene::resetCameraTracking() {
    cut_=true;
    nitrousView_=nitrousLag_=0.f;
    steamBudget_.reset();
    focusDistance_=0.f;
    cameraClearance_=1.f;
    roadReadAhead_={};
    cityStreamGuard_.reset();
    renderer_.resetHistory(false);
}

} // namespace relay
