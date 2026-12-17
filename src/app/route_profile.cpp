#include "game.hpp"
#include "performance_trace.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <jsd/engine.hpp>
#include <locale>
#include <stdexcept>
#include <vector>

namespace relay::app {
namespace {

constexpr unsigned warmupFrames=24, measuredFrames=120, physicsSteps=4;
constexpr float stepSeconds=1.f/120.f, frameSeconds=physicsSteps*stepSeconds;
using Milliseconds=std::chrono::duration<double,std::milli>;

struct RouteMark { V3 position; float metres; };

class Route {
public:
    std::string_view name, roads;
    std::vector<RouteMark> marks;

    void add(V3 position) {
        marks.push_back({position,marks.empty()?0.f:marks.back().metres+rf::distance(marks.back().position,position)});
    }

    V3 at(float metres) const {
        const auto next=std::upper_bound(marks.begin(),marks.end(),metres,
            [](float distance,const RouteMark& mark) { return distance<mark.metres; });
        if (next==marks.begin()) return next->position;
        if (next==marks.end()) return marks.back().position;
        const auto& a=*(next-1);
        return rf::mix(a.position,next->position,(metres-a.metres)/(next->metres-a.metres));
    }

    V3 heading(float metres) const { return rf::normalized(at(metres+2.2f)-at(metres-2.2f)); }
    float length() const { return marks.back().metres; }
};

Route motorwayRoute(const CityLayout& city) {
    const auto& motorway=city.highway().sections().at(2);
    const auto& entry=*std::ranges::min_element(motorway.stations,{},[](const HighwayStation& station) {
        return std::abs(station.center.x-110.f);
    });
    Route route{"motorway","M2 East-West Motorway, westbound through the Exchange",{}};
    for (unsigned i=0;i<=120;++i)
        route.add(motorway.at(entry.distance-2.f*float(i)).at(Highway::laneCenter(1)));
    return route;
}

void appendCityLeg(Route& route,const CityLayout& city,unsigned from,unsigned to,float first,float last) {
    const auto& street=city.streetBetween(from,to);
    const bool forward=street.junctions[0]==from;
    const float lane=street.laneCenter(forward,0);
    const auto sample=[&](float along) {
        const float station=forward?along:street.length-along;
        auto position=street.at(station,lane);
        position.y=city.streetElevation(street,station,lane);
        return position;
    };
    if (!route.marks.empty()) {
        const auto start=route.marks.back().position;
        const auto end=sample(first);
        auto junction=city.junctions()[from].position;
        junction.y=(start.y+end.y)*.5f;
        for (unsigned index=1;index<12;++index) {
            const float t=float(index)/12.f;
            route.add(rf::mix(rf::mix(start,junction,t),rf::mix(junction,end,t),t));
        }
    }
    for (unsigned index=0;index<=32;++index)
        route.add(sample(rf::mix(first,last,float(index)/32.f)));
}

Route cityRoute(const CityLayout& city) {
    Route route{"city","Sluice Bridge to North Quayside",{}};
    constexpr std::array junctions{19u,62u,61u};
    for (unsigned i=0;i+1<junctions.size();++i) {
        const float length=city.streetBetween(junctions[i],junctions[i+1]).length;
        const float reach=std::min(length*.90f,65.f);
        appendCityLeg(route,city,junctions[i],junctions[i+1],i==0?length-reach:9.f,i==0?length-9.f:reach);
    }
    return route;
}

Route nightReferenceRoute(const CityLayout& city) {
    Route route{"downtown-night","West Quayside, Sluice Bridge, North Quayside",{}};
    constexpr std::array junctions{18u,19u,62u,61u,60u};
    for (unsigned i=0;i+1<junctions.size();++i) {
        const float length=city.streetBetween(junctions[i],junctions[i+1]).length;
        appendCityLeg(route,city,junctions[i],junctions[i+1],i==0?length-55.f:9.f,length-9.f);
    }
    if (route.length()<300.f || route.length()>500.f) throw std::runtime_error("Downtown reference route is outside its expected length");
    return route;
}

void positionPlayer(Race& race,const Route& route,float metres,float speed) {
    auto& car=race.racers.front().vehicle;
    const auto heading=route.heading(metres);
    const float yaw=std::atan2(heading.x,heading.z)*.5f;
    auto body=car.state;
    body.position=route.at(metres)+V3{0,car.spec().ride+car.setup.rideOffset+.025f,0};
    body.rotation={0,std::sin(yaw),0,std::cos(yaw)};
    body.velocity=heading*speed;
    body.angularVelocity={};
    car.restoreMotion(race.world(),body);
    car.gear=speed>48.f?5:speed>1.f?3:1;
    car.rpm=speed>1.f?car.spec().redline*.57f:car.spec().idle;
}

} // namespace

void Game::captureNightReference(const std::filesystem::path& out) {
    std::filesystem::create_directories(out);
    if (!std::filesystem::is_empty(out)) throw std::runtime_error("Choose a fresh downtown reference output folder");
    const auto route=nightReferenceRoute(cityLayout());
    constexpr auto preset=GraphicsPreset::High;
    constexpr float fov=70.f;
    const auto driver=platform_.graphicsDriver();
    const unsigned settleFrames=driver.isSoftware()?3u:12u;
    const unsigned preloadLimit=driver.isSoftware()?16u:64u;
    auto options=graphics(preset,menu_.graphicsTier);
    options.fieldOfView=fov;
    options.renderer.renderScale=1.f;
    options.renderer.gpuTargetHz=0;
    options.renderer.frameInterpolation=false;
    if (driver.isSoftware()) {
        // Keep geometry and materials comparable while avoiding the most
        // expensive screen-space passes on a software rasterizer.
        options.renderer.reflections=gfx::Quality::Low;
        options.renderer.globalIllumination=gfx::GlobalIllumination::AmbientProbe;
        options.renderer.shadows=gfx::Quality::Low;
        options.renderer.volumetricFog=gfx::Quality::Off;
        options.renderer.stochasticLighting=false;
        options.renderer.reservoirLighting=false;
        options.renderer.autoExposure=false;
    }
    scene_.setGraphics(options);
    renderer_.setSettings(options.renderer);
    scene_.setViewport(platform_.width,platform_.height);
    scene_.prepare({},route.at(0.f));

    std::ofstream metadata(out/"reference.txt");
    metadata.exceptions(std::ios::failbit|std::ios::badbit);
    metadata.imbue(std::locale::classic());
    metadata<<"recipe=2\n"<<"game_version=" APEX_RELAY_VERSION "\n"
        <<"engine_version="<<jsd_game_engine_version()<<'\n'
        <<"backend="<<rf::graphicsPathName(driver.path)<<'\n'<<"adapter="<<driver.renderer<<'\n'
        <<"route="<<route.roads<<'\n'<<"route_metres="<<route.length()<<'\n'
        <<"preset="<<(driver.isSoftware()?"High (software reference)":"High")<<'\n'
        <<"fov="<<fov<<'\n'<<"width="<<platform_.width<<'\n'<<"height="<<platform_.height<<'\n'
        <<"preload_limit="<<preloadLimit<<'\n'<<"settle_frames="<<settleFrames<<'\n';
    metadata.close();
    std::ofstream frameLog(out/"reference.csv");
    frameLog.exceptions(std::ios::failbit|std::ios::badbit);
    frameLog.imbue(std::locale::classic());
    frameLog<<std::fixed<<std::setprecision(3);
    frameLog<<"condition,station_m,camera_x,camera_y,camera_z,target_x,target_y,target_z,fov_deg,width,height,"
        "visible_textures,visible_mips_pending,detailed_building_tiles,waiting_building_tiles,missing_structures,image\n";

    Race actor(layout_,productionCar,{},route.at(0.f),route.heading(0.f));
    actor.addCityScenery(scene_.cityArt());
    scene_.prepareDrivingVehicles(actor,{});
    actor.carLights=true;
    const std::array sampleDistances{14.f,112.f,226.f,route.length()-24.f};
    for (unsigned sample=0;sample<sampleDistances.size();++sample) {
        const float metres=sampleDistances[sample];
        const auto position=route.at(metres);
        auto heading=route.heading(metres);
        heading=rf::normalized(V3{heading.x,0.f,heading.z});
        const auto eye=position-heading*8.15f+V3{0,3.82f,0};
        const auto target=position+heading*18.f+V3{0,1.93f,0};
        const gfx::Camera camera{eye,rf::normalized(target-eye),fov,.1f,{},6200.f};
        scene_.warmCity(position,145.f);
        positionPlayer(actor,route,metres,0.f);
        actor.setWeather(BenchmarkPass{preset,true,BenchmarkSurface::Rain}.weather(122.));
        // Request the window, water and façade resources from this exact view
        // before any of the three conditions is rendered.
        unsigned still=0u;
        for (unsigned i=0;i<preloadLimit;++i) {
            scene_.race(actor,benchmarkEffects_,CameraView::Chase,1.f,0.f,{},&camera,false,nullptr,std::nullopt,true);
            renderer_.preloadSceneResources();
            const auto& uploads=renderer_.statistics();
            if (!uploads.pendingVisibleTextures && !uploads.meshUploadBytes) break;
            if (uploads.mipUploadBytes || uploads.meshUploadBytes) still=0u;
            else if (++still==4u) break;
        }
        renderer_.waitForGpu();
        for (const auto surface:{BenchmarkSurface::Dry,BenchmarkSurface::Wet,BenchmarkSurface::Rain}) {
            const BenchmarkPass pass{preset,true,surface};
            const auto condition=pass.fileStem();
            const auto image="downtown-"+std::to_string(sample+1u)+'-'+condition+".ppm";
            scene_.cameraCut();
            benchmarkEffects_.clear();
            benchmarkEffects_.configure(options.particles,options.decals);
            for (unsigned i=0;i<settleFrames;++i) {
                constexpr float dt=1.f/60.f;
                const auto weather=pass.weather(122.+double(i)*dt);
                actor.setWeather(weather);
                positionPlayer(actor,route,metres,0.f);
                actor.racers.front().vehicle.bodyWetness=weather.wetness*.68f;
                benchmarkEffects_.update(actor,{},dt,{});
                scene_.race(actor,benchmarkEffects_,CameraView::Chase,1.f,dt,{},&camera);
                renderer_.end();
                platform_.present();
            }
            renderer_.waitForGpu();
            const auto& stats=renderer_.statistics();
            if (stats.renderWidth!=unsigned(platform_.width) || stats.renderHeight!=unsigned(platform_.height))
                throw std::runtime_error("The downtown reference requires a fixed internal resolution");
            renderer_.screenshot(out/image);
            const auto& world=scene_.cityStreamingStats();
            frameLog<<condition<<','<<metres<<','<<camera.position.x<<','<<camera.position.y<<','<<camera.position.z<<','
                <<target.x<<','<<target.y<<','<<target.z<<','<<fov<<','
                <<stats.renderWidth<<','<<stats.renderHeight<<','<<world.visibleTextureRequests<<','<<world.visibleMipsPending
                <<','<<world.buildingTilesDetailed<<','<<world.buildingTilesWaiting<<','<<scene_.missingProfiledCityMeshes()
                <<','<<image<<'\n';
            frameLog.flush();
            std::cout<<image<<std::endl;
        }
    }
}

void Game::captureRouteProfile(const std::filesystem::path& out) {
    if (platform_.window && !platform_.setVSync(false))
        throw std::runtime_error("Could not disable VSync for the route profile");
    const unsigned renderWidth=unsigned(platform_.width),renderHeight=unsigned(platform_.height);
    const auto driver=platform_.graphicsDriver();
    const auto preset=driver.isSoftware()?GraphicsPreset::Minimal:GraphicsPreset::High;
    auto options=graphics(preset,menu_.graphicsTier);
    options.renderer.renderScale=1.f;
    options.renderer.gpuTargetHz=0;
    options.renderer.frameInterpolation=false;
    options.renderer.gpuProfiling=true;
    scene_.setGraphics(options);
    renderer_.setSettings(options.renderer);
    scene_.setViewport(platform_.width,platform_.height);
    const auto& city=cityLayout();
    const std::array routes{motorwayRoute(city),cityRoute(city)};
    scene_.prepare({},routes.front().at(0.f));

    PerformanceTrace trace(platform_,out);
    {
        std::ofstream metadata(trace.directory()/"route-profile.txt");
        metadata.exceptions(std::ios::failbit|std::ios::badbit);
        metadata.imbue(std::locale::classic());
        metadata<<"route_recipe=2\n"
            <<"game_version=" APEX_RELAY_VERSION "\n"
            <<"engine_version="<<jsd_game_engine_version()<<'\n'
            <<"backend="<<rf::graphicsPathName(driver.path)<<'\n'
            <<"adapter="<<driver.renderer<<'\n'
            <<"driver="<<driver.version<<'\n'
            <<"presentation="<<(platform_.window?"windowed":"offscreen")<<'\n'
            <<"width="<<renderWidth<<'\n'
            <<"height="<<renderHeight<<'\n'
            <<"preset="<<presetName(preset)<<'\n'
            <<"fov="<<options.fieldOfView<<'\n'
            <<"frames_per_scenario="<<measuredFrames<<'\n'
            <<"warmup_frames="<<warmupFrames<<'\n'
            <<"physics_hz=120\n"
            <<"physics_steps="<<physicsSteps<<'\n';
        metadata.close();
    }
    std::ofstream details(trace.directory()/"routes.txt");
    details.exceptions(std::ios::failbit|std::ios::badbit);
    std::ofstream streaming(trace.directory()/"streaming.csv");
    streaming.exceptions(std::ios::failbit|std::ios::badbit);
    details.imbue(std::locale::classic());
    streaming.imbue(std::locale::classic());
    streaming<<"scenario,frame,horizon_m,prediction_m,city_clusters_pending,visible_textures,visible_mips_pending,"
        "look_ahead_textures,look_ahead_upload_bytes,visible_upload_queue,look_ahead_upload_queue,"
        "oldest_texture_request_frames,building_tiles_detailed,building_tiles_waiting,building_look_ahead_meshes,"
        "prepared_texture_ram_bytes,prepared_texture_jobs_pending,prepared_texture_upload_bytes,visible_structures_pending,"
        "visible_structures_missing_after_upload,route_sample,route_metres,route_structures_retained\n";
    details<<"Apex Relay " APEX_RELAY_VERSION " | "<<driver.renderer<<" | "<<presetName(preset)<<'\n'
        <<platform_.width<<" x "<<platform_.height<<" fixed at 100% internal scale, VSync off.\n"
        <<warmupFrames<<" warm-up frames and "<<measuredFrames<<" measured frames per condition. "
        <<physicsSteps<<" simulation steps per frame at 120 Hz.\n"
        <<"The player follows fixed lane positions over the named roads. Traffic, physics and effects run normally.\n"
        <<"City uploads are scheduled between rendering and presentation, as in gameplay.\n";
    if (driver.isSoftware()) details<<"Software rendering. GPU timings describe the software driver.\n";
    else if (driver.isDirect3D12() || driver.path==rf::GraphicsPath::Direct3D11)
        details<<"Direct lighting is included in the opaque geometry GPU pass.\n";
    for (const auto& route:routes) {
        details<<route.name<<" | "<<route.roads<<" | "<<route.length()<<" m\n";
        scene_.warmCity(route.at(0.f),145.f);
        for (const auto& conditions:{BenchmarkPass{preset,false,BenchmarkSurface::Dry},
                                    BenchmarkPass{preset,true,BenchmarkSurface::Dry},
                                    BenchmarkPass{preset,true,BenchmarkSurface::Wet}}) {
            const auto scenario=std::string(route.name)+'-'+conditions.fileStem();
            std::cout<<scenario<<std::endl;
            Race actor(layout_,productionCar,{},route.at(0.f),route.heading(0.f));
            actor.addCityScenery(scene_.cityArt());
            scene_.prepareDrivingVehicles(actor,{});
            actor.carLights=conditions.night;
            scene_.cameraCut();
            benchmarkEffects_.clear();
            benchmarkEffects_.configure(options.particles,options.decals);
            const float speed=route.length()/(float(measuredFrames)*frameSeconds);
            // A short rendering tail lets timestamp queries from the last measured frames retire.
            for (unsigned i=0;i<warmupFrames+measuredFrames+6u;++i) {
                const bool moving=i>=warmupFrames;
                const unsigned sample=moving?std::min(i-warmupFrames,measuredFrames-1u):0u;
                const float metres=route.length()*float(sample)/float(measuredFrames);
                const bool measure=moving && i<warmupFrames+measuredFrames;
                FramePhases phases;
                FrameMeasurement measurement(phases);
                const auto started=Clock::now();
                const auto weather=conditions.weather(120.+double(i)*frameSeconds);
                actor.setWeather(weather);
                positionPlayer(actor,route,metres,moving?speed:0.f);
                actor.racers.front().vehicle.bodyWetness=weather.wetness*.68f;
                for (unsigned tick=0;tick<physicsSteps;++tick) actor.tick(stepSeconds,{});
                benchmarkEffects_.update(actor,actor.takeImpacts(),frameSeconds,actor.takeRoadsideImpacts());
                const auto beforeScene=Clock::now();
                scene_.race(actor,benchmarkEffects_,CameraView::Chase,1.f,frameSeconds);
                const auto beforeRender=Clock::now();
                renderer_.end();
                const auto beforeStream=Clock::now();
                scene_.streamCity(frameSeconds);
                const auto beforePresent=Clock::now();
                platform_.present();
                const auto finished=Clock::now();
                measurement.finish();
                const auto& stats=renderer_.statistics();
                if (!measure) {
                    trace.collectGpu(stats);
                    continue;
                }
                if (stats.renderWidth!=renderWidth || stats.renderHeight!=renderHeight)
                    throw std::runtime_error("The route profile requires a fixed internal resolution");
                phases.simulationMs=Milliseconds(beforeScene-started).count();
                phases.sceneMs=Milliseconds(beforeRender-beforeScene).count();
                phases.presentMs=Milliseconds(finished-beforePresent).count();
                phases.cityMs=Milliseconds(beforePresent-beforeStream).count();
                phases.renderMs=Milliseconds(beforeStream-beforeScene).count()+phases.presentMs;
                phases.frameMs=Milliseconds(finished-started).count();
                trace.record(phases,stats,actor.racers.front().vehicle.speed,false,scenario);
                const auto& world=scene_.cityStreamingStats();
                streaming<<scenario<<','<<stats.frameId<<','<<world.horizonMetres<<','<<world.predictionMetres
                    <<','<<scene_.pendingCityClusters()<<','<<world.visibleTextureRequests<<','<<world.visibleMipsPending
                    <<','<<world.lookAheadTextureRequests<<','<<stats.lookAheadMipUploadBytes
                    <<','<<stats.pendingVisibleTextures<<','<<stats.pendingLookAheadTextures
                    <<','<<stats.oldestTextureRequestFrames<<','<<world.buildingTilesDetailed
                    <<','<<world.buildingTilesWaiting<<','<<world.buildingLookAheadMeshes
                    <<','<<stats.texturePreparedRamBytes<<','<<stats.texturePreparedPending
                    <<','<<stats.texturePreparedUploadBytes<<','<<world.visibleStructuresPending
                    <<','<<scene_.missingProfiledCityMeshes()<<','<<sample<<','<<metres
                    <<','<<world.routeStructuresRetained<<'\n';
            }
        }
    }
    renderer_.waitForGpu();
    trace.collectGpu(renderer_.statistics());
    details.close();
    streaming.close();
    trace.finish();
}

} // namespace relay::app
