#include "game.hpp"
#include "performance_trace.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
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

Route cityRoute(const CityLayout& city) {
    Route route{"city","Sluice Bridge to North Quayside",{}};
    constexpr std::array junctions{19u,62u,61u};
    for (unsigned i=0;i+1<junctions.size();++i) {
        const auto& street=city.streetBetween(junctions[i],junctions[i+1]);
        const bool forward=street.junctions[0]==junctions[i];
        const float reach=std::min(street.length*.90f,65.f);
        const float first=i==0?street.length-reach:9.f;
        const float last=i==0?street.length-9.f:reach;
        const float lane=street.laneCenter(forward,0);
        const auto sample=[&](float along) {
            const float station=forward?along:street.length-along;
            auto position=street.at(station,lane);
            position.y=city.streetElevation(street,station,lane);
            return position;
        };
        if (!route.marks.empty()) {
            const auto from=route.marks.back().position;
            const auto to=sample(first);
            auto junction=city.junctions()[junctions[i]].position;
            junction.y=(from.y+to.y)*.5f;
            for (unsigned sampleIndex=1;sampleIndex<12;++sampleIndex) {
                const float t=float(sampleIndex)/12.f;
                route.add(rf::mix(rf::mix(from,junction,t),rf::mix(junction,to,t),t));
            }
        }
        for (unsigned sampleIndex=0;sampleIndex<=32;++sampleIndex)
            route.add(sample(rf::mix(first,last,float(sampleIndex)/32.f)));
    }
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
