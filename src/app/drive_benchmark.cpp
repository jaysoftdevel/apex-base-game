#include "game.hpp"
#include "city_preload.hpp"
#include "drive_history.hpp"
#include "drive_inspection.hpp"
#include <thread>
#include "loading_screen.hpp"
#include "performance_trace.hpp"
#include "screenshot.hpp"

#include <deque>

#include <frontier/jobs.hpp>
#include <jsd/engine.hpp>
#include <jsd/filesystem.hpp>
#include <jsd/project.hpp>
#include <frontier/sdl.hpp>
#include <fstream>
#include <iomanip>
#include <iostream>

namespace relay::app {
namespace {
using Kind=drive::Itinerary::Kind;
constexpr unsigned rate=drive::Itinerary::hz, ticks=drivingHz/rate, warmup=12, drain=8;
static_assert(drivingHz%rate==0 && 1200%drivingHz==0);
constexpr float framePeriod=1.f/rate;

double ms(Clock::duration d) { return std::chrono::duration<double,std::milli>(d).count(); }
std::optional<double> cpuDelta(std::optional<double> a,std::optional<double> b) {
    if (a && b && *b>=*a) return *b-*a;
    return {};
}

// The same submit/join path as driving. Scripted inputs never open a menu.
struct Playback {
    Input poll(bool,bool,bool) const { return {}; }
};
struct Sample {
    drive::Pose pose{};
    Control control{};
    Kind kind=Kind::Timed;
    unsigned physicsTicks{};
    bool reset{},seek{},inspected{};
    unsigned stage=9;
    double simulationSeconds{};
    float delta{};
    Race::DriveTimes times;
    std::uint64_t id{};
    unsigned traffic{},pendingTextures{},visibleMips{},pendingStructures{},buildingsWaiting{};
    std::size_t clusters{},textureRam{};
    float hour{};
    double advance{},hud{},submit{},wall{},guideTime{},navTime{},worldTime{},audioTime{};
    double simStart{},submitStart{},captureMs{};
    double planningMs{},lightingMs{},visibilitySubmitMs{},finishingMs{},trafficServiceMs{};
    bool captured{};
    bool rerouted{};
    std::optional<double> cpu,simCpu;
    unsigned compiled{},loaded{};
    double compileTime{},loadTime{};
};
std::ofstream reportFile(const std::filesystem::path& path) {
    std::ofstream out(path);
    out.exceptions(std::ios::failbit|std::ios::badbit);
    out.imbue(std::locale::classic());
    out<<std::fixed<<std::setprecision(4);
    return out;
}
}

drive::Itinerary Game::beginBenchmark(const DriveConfig& config,Scene::OpeningCar first,bool liveWindow) {
    if (liveWindow) scene_.startGarage(std::move(first));
    drive::Itinerary route(layout_,config.scenario.time);
    // Use the very first lane pose. A waypoint may be on a different side
    // of a streaming-cell boundary. The rest of the route stays navigation data.
    if (liveWindow && !scene_.cityReady()) startCityPreload(route.frames.front().position,false);
    return route;
}

void Game::serviceBenchmarkPreload(CarClass model) {
    scene_.streamLoadingCar(model);
    if (cityPreload_) cityPreload_->serviceMenuFrame();
}

void Game::driveBenchmark(const std::filesystem::path& out,GraphicsPreset preset,DriveConfig config,
                          const drive::Itinerary& route,
                          Clock::time_point launched,LoadingScreen* loading) {
    const auto& scenario=config.scenario;
    const auto model=scenario.model;
    auto conditions=scenario.prepareWeather();
    const bool live=!config.fixedStep;
    const bool sampled=config.sampled;
    const auto driver=platform_.graphicsDriver();
    const bool unsynced=!platform_.window || platform_.setVSync(false);
    if (!unsynced)
        std::clog<<"The driver declined the VSync setting. Display refresh may limit this run.\n";
    const auto options=graphics(preset,menu_.graphicsTier);
    // Keep the original game preset identity, including Minimal's dedicated rain path.
    scene_.setGraphics(options,preset);
    audio_.setTrafficBudget(preset);
    auto settings=options.renderer;
    settings.renderScale=config.initialScale(preset,settings.renderScale,platform_.height);
    settings.gpuProfiling=true;
    settings.frameInterpolation=false;
    settings.gpuTargetHz=0;
    renderer_.setSettings(settings);
    scene_.setViewport(platform_.width,platform_.height);
    if (loading) {
        loading->select(scene_,ui_,renderer_,LoadingCar::selected(model,{},{}));
        loading->update("Preparing benchmark",BenchmarkLoading::engineReady,true);
    }
    const auto progress=[&](std::string_view phase,float amount) {
        if (!loading) return;
        loading->update(phase,BenchmarkLoading::preparation(amount));
        if (loading->skipRequested()) throw jsd::shell::StartupCancelled{};
    };
    drive::Inspection inspector;
    drive::LayerTimings timings;
    drive::LayerToast layerToast;
    std::vector<drive::Action> actions;
    std::optional<Controls> controls;
    // Keep recorded/default runs in Chase. A viewer can change cameras without
    // changing their saved driving view, the route or the inspection clock.
    CameraView perspective=CameraView::Chase;
    bool cameraChanged=false,radioChanged=false;
    const auto radioMode=[&] { return inspector.paused?MusicMode::BenchmarkPaused:MusicMode::Benchmark; };
    bool requestShot=false;
    std::optional<float> hover,seekRequest;
    unsigned seeks=0;
    const auto pump=[&] {
        if (!controls) return;
        // Consume the same SDL event queue as a normal drive. Keep steering
        // scripted, and never time hidden or resized frames as full-screen work.
        const auto input=controls->poll(false,true,false);
        if (input.lostFocus) actions.clear();
        if (!input.lostFocus && (input.radioToggle || input.radioNext || input.radioStation || input.radioMute)) {
            updateMusic(input,radioMode());
            radioChanged=true;
        }
        if (input.camera && !input.lostFocus) {
            perspective=nextCameraView(perspective);
            cameraChanged=true;
        }
        if (input.screenshot && !input.lostFocus) requestShot=true;
        if (live) {
            hover=input.lostFocus?std::nullopt:DriveTimeline::hit(input.ui.x,input.ui.y);
            if (input.ui.click && hover) seekRequest=hover;
        }
        if (input.quit || input.ui.back) throw jsd::shell::StartupCancelled{};
        const int width=platform_.width,height=platform_.height;
        platform_.dimensions();
        constexpr unsigned minimized=0x40; // SDL_WINDOW_MINIMIZED
        if ((SDL_GetWindowFlags(platform_.window)&(vl::sdl::hidden|minimized)) ||
            platform_.width<=0 || platform_.height<=0 ||
            width!=platform_.width || height!=platform_.height)
            throw std::runtime_error("Display size changed. Keep the benchmark visible and restart the run.");
    };
    std::vector<float> windows;
    if (sampled) {
        const auto plan=route.schedule(true);
        for (std::size_t i=4;i<plan.size();++i)
            if (plan[i]==Kind::Timed && plan[i-1]!=Kind::Timed)
                windows.push_back(route.frames[i-4].metres);
    }
    std::size_t window=0;
    unsigned remaining=0;
    float transfer=0.f;
    std::optional<drive::Driver> pilot;
    PerformanceTrace trace(platform_,out,true);
    ScreenshotWriter shots(trace.directory(),menu_.screenshotFormat);
    unsigned saved=0,requested=0;
    float toast=0.f;
    const auto savedShot=[&] {
        ++saved;
        toast=2.4f;
    };
    // Read the back buffer exactly once on demand, before swapping. Use the
    // normal screenshot worker and keep the real readback cost in presentation time.
    const auto capture=[&](Sample* sample=nullptr) {
        if (!requestShot) return;
        const auto start=Clock::now();
        requestShot=false;
        ++requested;
        if (shots.finish()) savedShot();
        shots.submit([&]{return renderer_.captureRgba();});
        if (sample) {
            sample->captured=true;
            sample->captureMs=ms(Clock::now()-start);
        }
    };
    if (driver.isSoftware())
        std::clog<<"Software renderer active. This run cannot measure hardware GPU performance.\n";
    auto metadata=reportFile(trace.directory()/"run.txt");
    metadata<<"recipe=glassport-12\ngame=" APEX_RELAY_VERSION "\nengine="<<jsd_game_engine_version()
        <<"\nbackend="<<rf::graphicsPathName(driver.path)<<"\nadapter="<<driver.renderer<<"\ndriver="<<driver.version
        <<"\nsoftware="<<driver.isSoftware()<<"\nwindowed="<<(platform_.window!=nullptr)
        <<"\npresentation="<<(!platform_.window?"offscreen":menu_.fullscreen?"fullscreen":"windowed")
        <<"\nlogical_cpus="<<rf::availableHardwareThreads()<<"\nworker_threads="<<renderer_.preparationJobs().count()
        <<"\nvsync_disabled="<<unsynced<<"\naudio_device="<<audio_.available()<<"\nrequested_seconds="<<config.seconds
        <<"\npreset="<<presetName(preset)<<"\nrender_scale="<<settings.renderScale
        <<"\nmode="<<(live?"live":sampled?"sampled":"continuous")<<"\ncar="<<vehicleAssetStem(model)
        <<"\nweather="<<(scenario.weather==Weather::HeavyRain?"heavy rain":weatherName(scenario.weather))
        <<(conditions.wetness>=1.f?", saturated roads, ":conditions.wetness>0.f?", wet roads, ":", dry roads, ")
        <<scenario.clockLabel()<<"\ntime_of_day="<<(scenario.time==drive::Time::Route?"route":scenario.time==drive::Time::Day?"day":"night")
        <<"\nweather_id="<<drive::optionKey(weatherName(scenario.weather))<<"\nwetness="<<conditions.wetness
        <<"\nroute=Southhaven Docks / Glassport Sign Overlook / Station Approach / M45 Stadium Express North / M5 / M40 "
        <<route.at(route.stadiumPass).sector<<" / Glassport International Airport"
        <<"\nroute_length_m="<<route.ends.back()<<"\noverlook_m="<<route.ends[0]<<"\ncentre_m="<<route.ends[1]
        <<"\ntunnel_entry_m="<<route.ends[drive::Itinerary::TunnelEntry]<<"\ntunnel_m="<<route.tunnelPass
        <<"\ntunnel_hour="<<route.hourAt(route.tunnelPass)<<"\ntunnel_exit_m="<<route.ends[drive::Itinerary::TunnelExit]
        <<"\nstadium_m="<<route.stadiumPass<<"\nstadium_hour="<<route.hourAt(route.stadiumPass)
        <<"\nphysics_hz="<<drivingHz<<"\nticks_per_step="<<(live?0:ticks)
        <<"\nwarmup="<<warmup<<"\n";
    metadata.flush();
    std::cout<<"Driving "<<route.ends.back()<<" m with "<<vehicleAssetStem(model)<<", "<<presetName(preset)
             <<", "<<scenario.clockLabel()<<", "<<weatherName(scenario.weather)
             <<(live?", real-time frontend clock":sampled?", sampled test":", fixed-step test")<<"\n"
             <<(platform_.window?std::string("F12 saves a ")+screenshotLabel(menu_.screenshotFormat)+
                  " in the run's screenshots folder.\nSpace pauses. Left/right step 10 ms while paused. Comma/period change layers.\n":"")
             <<"Reports in "<<jsd::path_utf8(trace.directory())<<std::endl;
    std::string error;
    if (!gfx::saveSettings(trace.directory()/"requested.ini",renderer_.settings().requested,error) ||
        !gfx::saveSettings(trace.directory()/"effective.ini",renderer_.settings().effective,error))
        throw std::runtime_error("Failed to save benchmark settings "+error);

    const auto& start=route.frames.front();
    const auto startSetup=Clock::now();
    Race actor(layout_,model,{},start.position,start.heading);
    actor.setTrafficEnabled(true);
    const auto beforeDistrict=Clock::now();
    // These are elapsed waits on the loading thread, excluding any work
    // already completed in parallel with shader startup.
    auto phaseSince=beforeDistrict;
    unsigned cityStage=0;
    std::string cityPhase;
    const auto changePhase=[&](std::string_view phase,Clock::time_point now) {
        if (!cityPhase.empty()) {
            metadata<<"startup_city_stage_"<<cityStage<<"="<<cityPhase<<'\n'
                    <<"startup_city_stage_"<<cityStage<<"_ms="<<ms(now-phaseSince)<<'\n';
            ++cityStage;
        }
        cityPhase=phase;
        phaseSince=now;
    };
    const auto prepareDistrict=[&](std::string_view phase,float amount) {
        if (phase!=cityPhase) changePhase(phase,Clock::now());
        progress(phase,.82f*amount);
    };
    std::size_t overlapped=0;
    if (cityPreload_) {
        auto preloaded=joinCityPreload(&actor,prepareDistrict,overlapped);
        scene_.prepare(prepareDistrict,start.position,std::move(preloaded),preloadOrigin_);
    } else if (!scene_.cityReady()) scene_.prepare(prepareDistrict,start.position);
    else scene_.warmCity(start.position,CityBuild::entryRadius,prepareDistrict);
    const auto districtReady=Clock::now();
    changePhase({},districtReady);
    actor.addCityScenery(scene_.cityArt());
    drive::History<drive::Checkpoint> history;
    std::vector<RoadsideSign> originalSigns;
    if (platform_.window) {
        const auto signs=actor.roadsideSigns();
        originalSigns.assign(signs.begin(),signs.end());
        for (auto& sign:originalSigns) sign.body={};
    }
    conditions.hours=route.hourAt(0.f);
    conditions.seconds=120.;
    actor.setWeather(conditions);
    actor.carLights=true;
    actor.setAirTrafficClock(-1.,31u); // Follow the replay weather clock, even offscreen.
    const auto beforeVehicles=Clock::now();
    scene_.prepareDrivingVehicles(actor,[&](std::string_view phase,float amount) {
        progress(phase,.82f+.18f*amount);
    });
    const auto vehiclesReady=Clock::now();
    metadata<<"startup_actor_ms="<<ms(beforeDistrict-startSetup)
        <<"\nstartup_city_wait_ms="<<ms(districtReady-beforeDistrict)
        <<"\nstartup_scenery_bind_ms="<<ms(beforeVehicles-districtReady)
        <<"\nstartup_vehicle_wait_ms="<<ms(vehiclesReady-beforeVehicles)
        <<"\nstartup_models_overlapped="<<overlapped
        <<"\nstartup_district_radius_m="<<CityBuild::entryRadius
        <<"\nstartup_pending_clusters="<<scene_.pendingCityClusters()<<'\n';
    metadata.flush();
    if (loading) {
        loading->update("Starting benchmark",1.f,true);
        if (loading->skipRequested()) throw jsd::shell::StartupCancelled{};
    }
    if (platform_.window) {
        controls.emplace(platform_);
        controls->watchBenchmark(actions);
        if (live) SDL_ShowCursor(1);
    }
    scene_.cameraCut();
    effects_.clear();
    effects_.configure(options.particles,options.decals,preset==GraphicsPreset::Minimal);
    audio_.beginRace(audioGain(menu_.audio.game));
    if (controls) updateMusic({},radioMode());
    ui_.setCompactDrivingHud(controls?false:menu_.compactDrivingHud);
    ui_.setUnits(menu_.units);
    Navigation nav;
    unsigned selectedLeg=0;
    // The next sample is created by the simulation worker. References into a
    // deque survive an append, even on runs longer than the gameplay trace ring.
    std::deque<Sample> samples;
    const auto kind=[&](std::size_t i){return samples[i].kind;};
    double elapsed=0.;
    std::uint64_t totalTicks=0;
    float dt=framePeriod;
    double displayFps=0.,timedWall=0.;
    std::vector<RoadsideImpact> roadside;
    const auto checkpoint=[&] {
        history.record(elapsed,*pilot,nav,selectedLeg,actor,window,remaining,transfer);
    };
    // Normal submissions and inspection both use the same controller, route,
    // weather and fixed physics tick. No negative dt enters the solver.
    const auto advanceSim=[&](Sample& row,double next,bool first,bool replay) {
        const auto began=Clock::now();
        const auto beganCpu=currentThreadMilliseconds();
        row.delta=float(next-elapsed);
        elapsed=next;
        row.simulationSeconds=elapsed;
        const auto target=drive::tickAt(elapsed,drivingHz);
        row.physicsTicks=unsigned(target-totalTicks);
        totalTicks=target;
        row.pose=pilot->pose();
        const auto& pose=row.pose;
        const float hour=route.hourAt(pose.metres);
        conditions.seconds=120.+(live?elapsed:std::max(0.,elapsed-1./rate));
        conditions.hours=hour;
        actor.setWeather(conditions);
        row.simStart=ms(began-launched);
        const auto beforeNav=Clock::now();
        const auto revision=nav.revision();
        // Each stored pose is the result of the previous step. Compare the
        // current leg with the active waypoint, even across a skipped draw.
        if (first || row.seek || selectedLeg!=pose.leg) {
            nav.select(cityLayout(),pose.position,route.stops[pose.leg]);
            selectedLeg=pose.leg;
        } else nav.update(cityLayout(),pose.position);
        const auto afterNav=Clock::now();
        row.rerouted=nav.revision()!=revision;
        row.guideTime=ms(beforeNav-began);
        row.navTime=ms(afterNav-beforeNav);
        row.times={};
        Clock::duration worldTime{};
        roadside.clear();
        for (unsigned j=0;j<row.physicsTicks;++j) {
            const auto physicsStarted=Clock::now();
            const auto before=pilot->resets;
            pilot->tick(actor);
            if (before!=pilot->resets) {
                row.reset=true;
                const auto placed=pilot->pose();
                nav.select(cityLayout(),placed.position,route.stops[placed.leg]);
                selectedLeg=placed.leg;
                row.rerouted=true;
                if (!replay) std::cout<<"Traffic recovery at "<<placed.metres<<" m"<<std::endl;
            }
            actor.tick(float(drivingStep),pilot->input,false,nav.path(),&row.times,pilot->reserveAhead());
            worldTime+=Clock::now()-physicsStarted;
            const auto hits=actor.takeRoadsideImpacts();
            if (!replay) audio_.updateVehicleAudio(float(drivingStep),actor,audioGain(menu_.audio.game),false,hits);
            if (inspector.stage>=drive::Stage::Effects) {
                roadside.insert(roadside.end(),hits.begin(),hits.end());
                effects_.sampleTires(actor,&scene_.cityArt().pavingGrid);
            }
        }
        if (!replay && row.times.npcContactStarts)
            std::cerr<<"Player-traffic contact near "<<int(pose.metres)<<" m ("<<pose.sector<<")"<<std::endl;
        pilot->contacts+=row.times.npcContactStarts;
        row.pose=pilot->pose();
        row.control=pilot->input;
        if (sampled && row.physicsTicks) {
            if (!remaining && window<windows.size() && pose.metres>=windows[window]) {
                remaining=22;
                ++window;
            }
            row.kind=remaining ? (remaining>18?Kind::Lead:Kind::Timed) :
                pose.metres>=transfer ? Kind::Lead:Kind::Skip;
            if (remaining) --remaining;
            if (pose.metres>=transfer) transfer+=160.f;
        }
        const auto ended=Clock::now();
        row.simCpu=cpuDelta(beganCpu,currentThreadMilliseconds());
        row.advance=ms(ended-began);
        row.worldTime=ms(worldTime);
        row.audioTime=ms(ended-afterNav-worldTime);
        row.hour=hour;
        row.traffic=unsigned(actor.traffic().size());
    };
    bool recording=false;
    const auto simulate=[&](std::size_t i,double seconds) {
        auto& row=samples.emplace_back();
        if (!i) {
            pilot.emplace(route);
            window=remaining=0;
            transfer=0.f;
            if (recording) {
                nav.select(cityLayout(),pilot->pose().position,route.stops[0]);
                selectedLeg=0;
                checkpoint();
            }
        }
        if (i && seekRequest) {
            pilot->seek(actor,*seekRequest);
            seekRequest.reset();
            row.seek=true;
            history.clear();
            ++seeks;
        }
        const double next=live?elapsed+std::clamp(seconds,0.,maxDrivingSteps*drivingStep):
            drive::nextFixed(elapsed,ticks,drivingHz);
        advanceSim(row,next,!i && !recording,false);
        if (recording) checkpoint();
    };
    const auto advanceEffects=[&](float seconds) {
        // Drain collision events even when the visual simulation is disabled.
        if (inspector.stage>=drive::Stage::Effects)
            effects_.update(actor,actor.takeImpacts(),seconds,roadside);
        else (void)actor.takeImpacts();
    };
    const auto finishStep=[&] {
        // Reset history on the render thread after the simulation has joined.
        if (samples.back().reset || samples.back().seek) {
            scene_.cameraCut();
            effects_.clear();
        }
        advanceEffects(dt);
    };
    const auto draw=[&] {
        if (cameraChanged) {
            scene_.cameraCut();
            audio_.resetListener();
            samples.back().inspected=true;
            cameraChanged=false;
        }
        OrbitInput view{};
        if (perspective==CameraView::Chase) view.chaseYaw=route.stadiumYaw(samples.back().pose);
        const auto camera=scene_.race(actor,effects_,perspective,1.f,dt,view,nullptr,false,&nav,
            std::nullopt,false,!inspector.paused);
        const auto beforeHud=Clock::now();
        const auto& car=actor.racers.front().vehicle;
        if (!inspector.paused) audio_.setListener(camera.position,rf::cross(camera.direction,{0,1,0}),car.state.velocity,perspective==CameraView::Cockpit,false,dt);
        const auto& here=samples.back().pose;
        const DriveReadout readout{presetName(preset),here.sector,here.metres/route.ends.back(),
                                   timedWall*.001,trace.lastUsage(),hover,
                                   hover?route.at(*hover*route.ends.back()).sector:std::string_view{},
                                   inspector.name(),unsigned(inspector.stage),inspector.paused,elapsed,layerToast.present(Clock::now())};
        ui_.driving(actor,layout_,scene_.vehicleArt(model).fitment(),perspective,false,false,1u,
            careerCarRating(model,{},car.bodyStyle),{},&nav,scene_.cityArt().mapBuildings,nullptr,dt,nullptr,1.f,(live || controls)?&readout:nullptr);
        if (live || controls) {
            drawRadio(true,actor.weather());
            radioChanged=false;
            if (displayFps>0.) ui_.fps(displayFps,true);
            toast=std::max(0.f,toast-dt);
            if (shots.saved()) savedShot();
            if (toast>0.f && !requestShot) ui_.screenshotToast(rf::clamp(toast/.38f),true);
        }
        return beforeHud;
    };
    const auto beforeWarmup=Clock::now();
    std::uint64_t warmCopyBytes=0,warmMipBytes=0;
    for (unsigned j=0;j<warmup;++j) {
        pump();
        samples.clear();
        elapsed=0.;
        totalTicks=0;
        simulate(0,framePeriod);
        finishStep();
        draw();
        renderer_.end();
        scene_.streamCity(dt);
        capture();
        platform_.present();
        const auto& stats=renderer_.statistics();
        warmCopyBytes+=stats.copyMipUploadBytes;
        warmMipBytes+=stats.mipUploadBytes;
        trace.collectGpu(stats);
    }
    renderer_.waitForGpu();
    const auto& first=renderer_.statistics();
    const auto outputWidth=first.outputWidth,outputHeight=first.outputHeight;
    if (!outputWidth || !outputHeight || !first.renderWidth || !first.renderHeight)
        throw std::runtime_error("Benchmark received an empty framebuffer");
    const auto width=first.renderWidth,height=first.renderHeight;
    metadata<<"warmup_copy_queue_ready="<<first.textureCopyQueueReady
        <<"\nwarmup_copy_inflight_textures="<<first.copyMipInFlightTextures
        <<"\nwarmup_copy_mip_bytes="<<warmCopyBytes
        <<"\nwarmup_mip_bytes="<<warmMipBytes
        <<"\nwarmup_gpu_local_usage_bytes="<<first.gpuMemoryUsageBytes
        <<"\nwarmup_gpu_local_budget_bytes="<<first.gpuMemoryBudgetBytes<<'\n';
    metadata<<"width="<<width<<"\nheight="<<height<<"\noutput_width="<<outputWidth<<"\noutput_height="<<outputHeight<<"\n";
    Playback playback;
    DrivingPipeline<Playback,bool> pipeline(playback);
    std::cout<<"Warmup complete, "<<width<<" x "<<height<<" render, "<<ms(Clock::now()-beforeWarmup)<<" ms"<<std::endl;
    auto shaderBase=renderer_.shaderCacheStatistics();
    metadata<<"startup_programs_compiled="<<shaderBase.compiled<<"\nstartup_programs_loaded="<<shaderBase.loaded
            <<"\nstartup_compile_ms="<<shaderBase.compileMilliseconds
            <<"\nstartup_program_load_ms="<<shaderBase.loadMilliseconds<<'\n';
    auto previousCpu=processMilliseconds();
    const auto driveCpu=previousCpu;
    auto previous=Clock::now();
    const auto beganDrive=previous;
    Clock::duration excluded{};
    double excludedCpu=0.;
    recording=bool(controls);
    samples.clear();
    elapsed=0.;
    totalTicks=0;
    std::size_t count=0;
    double fpsMs=0.;
    unsigned fpsFrames=0;
    // Also restore presentation state on Escape, focus/resize failures and
    // exceptions. The renderer can be reused by an enclosing game session.
    struct RestorePresentation {
        gfx::Renderer& renderer;
        Interface& hud;
        const gfx::GraphicsSettings& original;
        bool compact;
        ~RestorePresentation() noexcept {
            hud.setCompactDrivingHud(compact);
            try { renderer.inspect(drive::Stage::Full,original); }
            catch (const std::exception& e) { std::cerr<<"Preset restore failed. "<<e.what()<<'\n'; }
        }
    } restore{renderer_,ui_,settings,menu_.compactDrivingHud};
    // Called after the previous submission has joined. No worker can mutate
    // the actor or append to the trace while a user is inspecting a frame.
    const auto reposition=[&](Sample& current,double target,bool jump) {
        if (jump) {
            pilot->seek(actor,*seekRequest);
            seekRequest.reset();
            ++seeks;
            history.clear();
            current.seek=true;
        }
        const bool rewind=target<elapsed;
        if (rewind || jump) {
            effects_.clear();
            roadside.clear();
            scene_.cameraCut();
            renderer_.resetHistory();
        }
        if (rewind) {
            const auto& base=history.rewind(target);
            base.state.restore(actor,originalSigns);
            pilot.emplace(base.pilot);
            nav=base.nav;
            selectedLeg=base.leg;
            elapsed=base.at;
            totalTicks=drive::tickAt(elapsed,drivingHz);
            window=base.window;
            remaining=base.remaining;
            transfer=base.transfer;
            conditions=actor.weather();
        }
        const auto replayTo=[&](double end) {
            Sample slice;
            slice.seek=jump;
            advanceSim(slice,end,false,true);
            if (slice.reset) {
                scene_.cameraCut();
                effects_.clear();
            }
            if (slice.delta>0.f) advanceEffects(slice.delta);
        };
        if (rewind) {
            auto it=std::upper_bound(history.boundaries.begin(),history.boundaries.end(),elapsed);
            for (;it!=history.boundaries.end();++it) replayTo(*it);
        }
        if (target>elapsed || jump) replayTo(target);
        checkpoint();
        current.pose=pilot->pose();
        current.control=pilot->input;
        current.traffic=unsigned(actor.traffic().size());
        current.hour=actor.weather().hours;
        current.simulationSeconds=elapsed;
        current.inspected=true;
    };
    const auto inspect=[&](Sample& current) {
        const auto entered=Clock::now();
        const auto cpuStart=processMilliseconds();
        const unsigned before=inspector.pauses;
        bool dirty=true;
        do {
            const auto was=inspector.stage;
            const double lastTime=elapsed;
            if (inspector.paused && seekRequest) reposition(current,elapsed,true);
            bool layerKey=false;
            for (auto action:actions) {
                if (action==drive::Action::Less || action==drive::Action::More) layerKey=true;
                if (auto t=inspector.press(action,elapsed,history.origin())) {
                    if (*t<elapsed || (*t>elapsed && !pilot->done())) reposition(current,*t,false);
                }
                if (action==drive::Action::Pause) updateMusic({},radioMode());
                if (action==drive::Action::Pause && inspector.paused) {
                    audio_.silence(0.f);
                    if (seekRequest) reposition(current,elapsed,true);
                }
            }
            actions.clear();
            if (was!=inspector.stage) {
                renderer_.inspect(inspector.stage,settings);
                if (was>=drive::Stage::Effects && inspector.stage<drive::Stage::Effects)
                    effects_.clear();
                fpsMs=0.;
                fpsFrames=0;
                current.inspected=true;
            }
            if (layerKey) layerToast.show(Clock::now());
            if (!inspector.paused) break;
            // Keep the presented buffer still when idle. F12 explicitly
            // redraws the current layer into the back buffer before readback.
            if (shots.saved()) { savedShot(); dirty=true; }
            if (dirty || requestShot || layerToast.needsClear(Clock::now())) {
                // Advance camera damping only with user-requested forward time.
                dt=float(std::clamp(elapsed-lastTime,0.,.1));
                draw();
                renderer_.end();
                capture();
                platform_.present();
                trace.collectGpu(renderer_.statistics());
                timings.collect(renderer_.statistics());
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
            const auto oldHover=hover;
            pump();
            dirty=cameraChanged || radioChanged || !actions.empty() || hover!=oldHover || seekRequest.has_value();
        } while (true);
        if (before!=inspector.pauses) {
            current.inspected=true;
            audio_.resetListener();
            renderer_.resetHistory();
            dt=0.f;
        }
        const auto cpuEnd=processMilliseconds();
        excludedCpu+=cpuDelta(cpuStart,cpuEnd).value_or(0.);
        const auto delay=Clock::now()-entered;
        previous+=delay;
        if (previousCpu) *previousCpu+=cpuDelta(cpuStart,cpuEnd).value_or(0.);
        excluded+=delay;
        pipeline.resetClock();
        shaderBase=renderer_.shaderCacheStatistics();
    };
    simulate(0,live?drivingStep:framePeriod);
    for (std::size_t i=0;i<samples.size();++i) {
        auto& sample=samples[i];
        const auto& pose=sample.pose;
        dt=std::max(.000001f,sample.delta);
        if (kind(i)!=Kind::Skip || i%15u==0) pump();
        const bool inspecting=!actions.empty();
        if (inspecting) {
            finishStep();
            inspect(sample);
        }
        sample.stage=unsigned(inspector.stage);
        if (kind(i)==Kind::Skip) {
            if (!inspecting) finishStep();
            if (!pilot->done()) simulate(i+1,framePeriod);
            continue;
        }
        if (sampled && kind(i)==Kind::Lead && (!i || samples[i-1].pose.sector!=pose.sector || remaining==18))
            std::cout<<pose.sector<<" "<<int(pose.metres)<<" m, "<<ms(Clock::now()-beganDrive-excluded)*.001<<" s"<<std::endl;
        const auto started=Clock::now();
        const auto workCpu=processMilliseconds();
        FramePhases phases;
        FrameMeasurement measure(phases);
        pipeline.acquire(false,true,false);
        if (!inspecting) finishStep();
        const auto sceneStart=Clock::now();
        const auto beforeHud=draw();
        const auto beforeSubmit=Clock::now();
        const auto job=pipeline.submit(renderer_.preparationJobs(),[&](double seconds,const Input&) {
            if (live) {
                if ((!pilot->done() || seekRequest) && (!config.seconds || started-beganDrive-excluded<std::chrono::seconds(config.seconds)))
                    simulate(i+1,seconds);
            } else if (!pilot->done()) simulate(i+1,framePeriod);
            return true;
        },[&]{ renderer_.end(); });
        const auto beforeCity=Clock::now();
        scene_.streamCity(dt);
        const auto beforePresent=Clock::now();
        capture(&sample);
        platform_.present();
        const auto now=Clock::now();
        measure.finish();
        const auto cpu=processMilliseconds();
        const auto& stats=renderer_.statistics();
        if (stats.renderWidth!=width || stats.renderHeight!=height ||
            stats.outputWidth!=outputWidth || stats.outputHeight!=outputHeight)
            throw std::runtime_error("Benchmark resolution changed during measurement");
        const auto& city=scene_.cityStreamingStats();
        // The engine owns cumulative counters. Read after submission and
        // attribute only new work since the preceding draw. Drivers may also
        // compile internally without reporting a build to the engine.
        const auto& shaders=renderer_.shaderCacheStatistics();
        sample.compiled=shaders.compiled-std::min(shaderBase.compiled,shaders.compiled);
        sample.loaded=shaders.loaded-std::min(shaderBase.loaded,shaders.loaded);
        sample.compileTime=std::max(0.,shaders.compileMilliseconds-shaderBase.compileMilliseconds);
        sample.loadTime=std::max(0.,shaders.loadMilliseconds-shaderBase.loadMilliseconds);
        shaderBase=shaders;
        sample.id=stats.frameId;
        sample.submitStart=ms(beforeSubmit-launched);
        sample.hud=ms(beforeSubmit-beforeHud);
        sample.submit=ms(beforeCity-beforeSubmit);
        sample.clusters=scene_.pendingCityClusters();
        sample.pendingTextures=stats.pendingVisibleTextures;
        sample.visibleMips=city.visibleMipsPending;
        sample.pendingStructures=city.visibleStructuresPending;
        sample.buildingsWaiting=city.buildingTilesWaiting;
        sample.textureRam=stats.texturePreparedRamBytes;
        sample.planningMs=city.planningMs;
        sample.lightingMs=city.lightingMs;
        sample.visibilitySubmitMs=city.visibilitySubmitMs;
        sample.finishingMs=city.finishingMs;
        sample.trafficServiceMs=city.trafficServiceMs;
        phases.frameMs=ms(now-started);
        phases.simulationMs=ms(sceneStart-started);
        phases.sceneMs=ms(beforeHud-sceneStart);
        phases.presentMs=ms(now-beforePresent);
        phases.cityMs=ms(beforePresent-beforeCity);
        phases.renderMs=ms(beforeCity-sceneStart)+phases.presentMs;
        phases.nextSimulationMs=job.simulationMs;
        phases.simulationOverlapMs=job.overlapMs;
        phases.simulationJoinMs=job.joinMs;
        if (kind(i)==Kind::Timed) {
            sample.wall=ms(now-previous);
            sample.cpu=cpuDelta(previousCpu,cpu);
            trace.record(phases,stats,pose.speed,false,pose.sector);
            trace.observeInterval(sample.wall*.001);
            timedWall+=sample.wall;
            ++count;
            // Preserve the full trace. Keep switches, shots, seeks and program
            // warm-up out of the steady-state comparison and the new FPS window.
            if (!sample.inspected && !sample.seek && !sample.captured && !sample.compiled && !sample.loaded
                    && sample.wall>0.) {
                timings.record(inspector.stage,stats,sample.wall,sample.cpu);
                fpsMs+=sample.wall;
                ++fpsFrames;
            }
            if ((live || controls) && fpsMs>=500.) {
                displayFps=1000.*fpsFrames/fpsMs;
                fpsMs=0.;
                fpsFrames=0;
            }
        } else {
            sample.wall=phases.frameMs;
            sample.cpu=cpuDelta(workCpu,cpu);
            trace.collectGpu(stats);
        }
        timings.collect(stats);
        previous=now;
        previousCpu=cpu;
    }
    const auto endDrive=Clock::now();
    const auto endCpu=processMilliseconds();
    // Allow delayed timestamp queries to retire without charging a synchronous
    // readback or a per-frame GPU drain to the measured drive.
    for (unsigned j=0;j<drain;++j) {
        pump();
        draw();
        renderer_.end();
        capture();
        // Take an optional reference from the last untimed output. Keep buffer
        // readback, file I/O and image encoding out of every measured interval.
        if (config.snapshot && j+1==drain) {
            try {
                const auto file=std::string("finish")+screenshotExtension(menu_.screenshotFormat);
                writeScreenshot(renderer_.captureRgba(),trace.directory()/file,menu_.screenshotFormat);
                metadata<<"snapshot="<<file<<'\n';
            } catch (const std::exception& e) {
                std::cerr<<"Benchmark snapshot unavailable. "<<e.what()<<'\n';
            }
        }
        platform_.present();
        trace.collectGpu(renderer_.statistics());
        timings.collect(renderer_.statistics());
    }
    renderer_.waitForGpu();
    trace.collectGpu(renderer_.statistics());
    timings.collect(renderer_.statistics());
    trace.finish();
    if (shots.finish()) savedShot();
    auto csv=reportFile(trace.directory()/"drive.csv");
    csv<<"step,scenario,metres,x,y,z,kmh,hour,traffic,kind,frame_id,physics_nav_audio_ms,wall_ms,process_cpu_ms,hud_ms,"
         "submit_join_ms,pending_clusters,pending_textures,visible_mips,pending_structures,waiting_buildings,texture_prepared_bytes,"
         "sim_start_ms,guide_ms,navigation_ms,route_changed,world_ticks_ms,audio_impacts_tires_ms,submit_start_ms,"
         "traffic_update_ms,vehicle_gates_ms,physics_solve_ms,contacts_finish_ms,cleanup_ms,"
         "simulation_thread_cpu_ms,programs_compiled,program_compile_ms,programs_loaded,program_load_ms,physics_ticks,simulation_delta_s,throttle,brake,steer,npc_contact_starts,handbrake,screenshot,screenshot_ms,"
         "city_planning_ms,city_lighting_ms,city_visibility_submit_ms,city_finishing_ms,timeline_seek,render_stage,simulation_time_ms,inspection_change,traffic_service_ms\n";
    // Include skipped draws in the clock. Seeking over a marker is not a crossing.
    for (std::size_t i=0;i<samples.size();++i) {
        const auto& s=samples[i];
        if (i && !s.seek) {
            const auto crossed=[&](float d){ return samples[i-1].pose.metres<d && s.pose.metres>=d; };
            if (crossed(route.tunnelPass))
                metadata<<"tunnel_sim_s="<<s.simulationSeconds<<"\ntunnel_step="<<i<<'\n';
            if (crossed(route.stadiumPass))
                metadata<<"stadium_sim_s="<<s.simulationSeconds<<"\nstadium_step="<<i<<'\n';
        }
        const auto& p=s.pose;
        csv<<i<<','<<p.sector<<','<<p.metres<<','<<p.position.x<<','<<p.position.y<<','<<p.position.z
           <<','<<3.6f*p.speed<<','<<s.hour<<','<<s.traffic<<','
           <<(kind(i)==Kind::Timed?"timed":kind(i)==Kind::Lead?"lead":"skip")<<',';
        if (kind(i)!=Kind::Skip) csv<<s.id;
        csv<<','<<s.advance;
        if (kind(i)!=Kind::Skip) {
            csv<<','<<s.wall<<',';
            if (s.cpu) csv<<*s.cpu;
            csv<<','<<s.hud<<','<<s.submit<<','<<s.clusters<<','<<s.pendingTextures<<','<<s.visibleMips
               <<','<<s.pendingStructures<<','<<s.buildingsWaiting<<','<<s.textureRam;
        } else csv<<",,,,,,,,,,";
        csv<<','<<s.simStart<<','<<s.guideTime<<','<<s.navTime<<','<<s.rerouted<<','<<s.worldTime<<','<<s.audioTime<<',';
        if (kind(i)!=Kind::Skip) csv<<s.submitStart;
        csv<<','<<s.times.traffic<<','<<s.times.vehicle<<','<<s.times.physics<<','<<s.times.contacts<<','<<s.times.cleanup<<',';
        if (s.simCpu) csv<<*s.simCpu;
        if (kind(i)!=Kind::Skip) csv<<','<<s.compiled<<','<<s.compileTime<<','<<s.loaded<<','<<s.loadTime;
        else csv<<",,,,";
        csv<<','<<s.physicsTicks<<','<<s.delta<<','<<s.control.throttle<<','<<s.control.brake<<','<<s.control.steer<<','<<s.times.npcContactStarts
           <<','<<s.control.handbrake<<','<<s.captured<<','<<s.captureMs;
        if (kind(i)!=Kind::Skip) csv<<','<<s.planningMs<<','<<s.lightingMs<<','<<s.visibilitySubmitMs<<','<<s.finishingMs;
        else csv<<",,,,";
        csv<<','<<s.seek<<','<<s.stage<<','<<s.simulationSeconds*1000.<<','<<s.inspected<<',';
        if (kind(i)!=Kind::Skip) csv<<s.trafficServiceMs;
        csv<<'\n';
    }
    csv.close();
    if (inspector.changes) {
        auto layers=reportFile(trace.directory()/"render-layers.csv");
        layers<<"stage,name,frames,fps,mean_frame_ms,mean_process_cpu_ms,gpu_samples,mean_gpu_ms,"
                "mean_draw_calls,mean_graph_passes,mean_local_lights,mean_particle_sprites\n";
        for (unsigned index=0;index<timings.results.size();++index) {
            const auto& m=timings.results[index];
            if (!m.frames) continue;
            layers<<index+1<<','<<drive::Inspection::label(drive::Stage(index+1))<<','<<m.frames<<','
                  <<1000.*m.frames/m.wall<<','<<m.wall/m.frames<<',';
            if (m.cpuFrames) layers<<m.cpu/m.cpuFrames;
            layers<<','<<m.gpuFrames<<',';
            if (m.gpuFrames) layers<<m.gpu/m.gpuFrames;
            layers<<','<<m.draws/m.frames<<','<<m.passes/m.frames<<','<<m.lights/m.frames<<','
                  <<m.particles/m.frames<<'\n';
        }
        layers.close();
    }
    metadata<<"inspection_pauses="<<inspector.pauses<<"\ninspection_steps="<<inspector.steps
            <<"\nlayer_changes="<<inspector.changes<<"\ninspection_ms="<<ms(excluded)<<'\n';
    metadata<<"steps="<<samples.size()<<"\nexpected_frames="<<count<<"\nphysics_ticks="<<totalTicks
            <<"\ndistance_m="<<samples.back().pose.metres<<"\ntimeline_seeks="<<seeks<<"\nroute_complete="<<(pilot->done() && !seeks)
            <<"\ntraffic_resets="<<pilot->resets<<"\nrecovery_metres="<<pilot->recoveryMetres
            <<"\nnpc_contact_starts="<<pilot->contacts<<"\nbraking_ticks="<<pilot->brakingTicks
            <<"\nscreenshot_requests="<<requested<<"\nscreenshots="<<saved<<"\ndrifts="<<pilot->drifts
            <<"\npass_attempts="<<pilot->passAttempts<<"\novertakes="<<pilot->overtakes
            <<"\nblocked_pass_attempts="<<pilot->blockedPassAttempts<<"\nblocked_overtakes="<<pilot->blockedOvertakes
            <<"\nmultilane_overtakes="<<pilot->multiLaneOvertakes<<"\nopposing_overtakes="<<pilot->opposingOvertakes
            <<"\nturn_lane_overtakes="<<pilot->turnLaneOvertakes<<'\n';
    metadata<<"load_ms="<<ms(beforeWarmup-launched)<<"\nwarmup_ms="<<ms(beganDrive-beforeWarmup)
            <<"\ndrive_ms="<<ms(endDrive-beganDrive-excluded)<<"\nprocess_cpu_ms=";
    if (auto total=cpuDelta(driveCpu,endCpu)) metadata<<std::max(0.,*total-excludedCpu);
    metadata<<"\ntimed_ms="<<timedWall<<"\nlaunch_to_report_ms="<<ms(Clock::now()-launched)<<"\ncomplete=1\n";
    metadata.close();
    std::cout<<count<<" measured frames, "<<1000.*double(count)/timedWall<<" FPS, drive wall "
             <<ms(endDrive-beganDrive-excluded)*.001<<" s\n";
}
}
