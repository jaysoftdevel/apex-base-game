#include "run.hpp"
#include "display.hpp"
#include "game.hpp"
#include "drive_route.hpp"
#include "performance_trace.hpp"
#include "renderer_check.hpp"
#include "sdl_game.hpp"
#include "loading_screen.hpp"
#include "launch_splash.hpp"
#ifdef __linux__
#include "graphics_guard.hpp"
#endif

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdlib>
#include <frontier/jobs.hpp>
#include <future>
#include <iostream>
#include <jsd/asset_package.hpp>
#include <jsd/assets.hpp>
#include <jsd/filesystem.hpp>
#include <stdexcept>

namespace relay::app {

namespace {
constexpr char title[]="Apex Relay";
constexpr auto optionalShaderBudget=std::chrono::milliseconds(2500);

bool pipelineEnabled() {
    if (rf::availableHardwareThreads()<2) return false;
#ifdef _MSC_VER
    char value[24]{};
    std::size_t length{};
    if (getenv_s(&length,value,sizeof(value),"APEX_FRAME_PIPELINE")) return true;
#else
    const auto* value=std::getenv("APEX_FRAME_PIPELINE");
    if (!value) return true;
#endif
    return std::string_view(value)!="0";
}
}

int runApexRelay(int argc,char** argv) {
    const auto launched=Clock::now();
    try {
        if (argc==2 && std::string_view(argv[1])=="--version") {
            std::cout<<"Apex Relay "<<APEX_RELAY_VERSION<<'\n';
            return 0;
        }
        if (argc==2 && std::string_view(argv[1])=="--list-benchmark-cars") {
            for (auto model:playableCars)
                std::cout<<vehicleAssetStem(model)<<"  "<<carSpec(model).name<<'\n';
            return 0;
        }
        configureWindowIdentity();
        constexpr auto desktopRendering=rf::DesktopRendering::PreferNative;
#ifdef _WIN32
        const auto diagnosticRendering=desktopRendering;
#else
        constexpr auto diagnosticRendering=rf::DesktopRendering::Automatic;
#endif
        const auto mode=argc>1?std::string_view(argv[1]):std::string_view{};
        const bool drive=mode=="--drive-benchmark";
        DriveConfig driveConfig;
        bool haveCar=false;
        bool driveWindow=false,driveOffscreen=false;
        std::string_view driveSize;
        std::optional<GraphicsPreset> drivePreset;
        if (drive) {
            bool haveTime=false,haveWeather=false;
            bool valid=argc>=5 && *argv[2] && std::string_view(argv[3])=="--preset";
            if (valid) {
                std::string value=argv[4];
                for (auto& ch:value) ch=char(std::toupper(static_cast<unsigned char>(ch)));
                if (value=="MINIMAL") drivePreset=GraphicsPreset::Minimal;
                if (value=="PERFORMANCE") drivePreset=GraphicsPreset::Performance;
                if (value=="HIGH") drivePreset=GraphicsPreset::High;
                if (value=="MAX") drivePreset=GraphicsPreset::Max;
                for (int i=5;i<argc;++i) {
                    const std::string_view option=argv[i];
                    if (option=="--car" && !haveCar && i+1<argc) {
                        haveCar=true;
                        const auto model=drive::selectCar(argv[++i]);
                        if (!model) {
                            std::cerr<<"Unknown playable car '"<<argv[i]<<"'. Use --list-cars in the benchmark launcher.\n";
                            return 2;
                        }
                        driveConfig.scenario.model=*model;
                    } else if (option=="--time" && !haveTime && i+1<argc) {
                        haveTime=true;
                        const auto key=drive::optionKey(argv[++i]);
                        if (key=="day") driveConfig.scenario.time=drive::Time::Day;
                        else if (key=="night") driveConfig.scenario.time=drive::Time::Night;
                        else if (key!="route") valid=false;
                    } else if (option=="--weather" && !haveWeather && i+1<argc) {
                        haveWeather=true;
                        const auto weather=drive::selectWeather(argv[++i]);
                        if (weather) driveConfig.scenario.weather=*weather;
                        else valid=false;
                    } else if (option=="--sampled" && !driveConfig.sampled) driveConfig.sampled=true;
                    else if (option=="--snapshot" && !driveConfig.snapshot) driveConfig.snapshot=true;
                    else if (option=="--offscreen" && !driveOffscreen) driveOffscreen=true;
                    else if (option=="--fixed-step" && !driveConfig.fixedStep) driveConfig.fixedStep=true;
                    else if (option=="--size" && i+1<argc && driveSize.empty()) {
                        driveSize=argv[++i];
                        if (driveSize.empty()) valid=false;
                    } else if (option=="--seconds" && i+1<argc && !driveConfig.seconds) {
                        const std::string_view seconds=argv[++i];
                        const auto [end,error]=std::from_chars(seconds.data(),seconds.data()+seconds.size(),driveConfig.seconds);
                        if (error!=std::errc{} || end!=seconds.data()+seconds.size() || !driveConfig.seconds) valid=false;
                    }
                    else if (option=="--windowed" && !driveWindow) driveWindow=true;
                    else if (option=="--preset-scale" && !driveConfig.presetScale && !driveConfig.native) driveConfig.presetScale=true;
                    else if (option=="--native" && !driveConfig.native && !driveConfig.presetScale) driveConfig.native=true;
                    else valid=false;
                }
            }
            if (driveConfig.sampled) driveConfig.fixedStep=true;
            if (!valid || !drivePreset || (driveWindow && driveOffscreen) ||
                (driveConfig.seconds && driveConfig.fixedStep)) {
                std::cerr<<"Usage: apex-relay --drive-benchmark DIRECTORY --preset minimal|performance|high|max "
                           "[--car MODEL] [--time route|day|night] [--weather clear|overcast|showers|heavy-rain|sea-fog] "
                           "[--windowed | --offscreen] [--size WIDTHxHEIGHT] [--fixed-step | --sampled | --seconds N] [--preset-scale | --native] [--snapshot]\n";
                return 2;
            }
        }
#ifdef _WIN32
        if (mode=="--probe-renderer" && argc==2) {
            try {
                rf::Platform platform(true,320,180,false,title,{},desktopRendering);
                return 0;
            } catch (const std::runtime_error& error) {
                std::cerr<<error.what()<<'\n';
                return 30; // tools/windows.py can try the other installed renderer.
            }
        }
#endif
        // Accept older shortcuts. All normal launches include the car selector.
        const bool legacyGarageFlag=mode=="--dev-garage" && argc==2;
        const bool tracePerformance=mode=="--diagnose-fps" && argc==3;
        if ((mode=="--gpu-info" || mode=="--graphics-check") && argc==2) {
            std::optional<rf::Platform> platform;
            try {
                platform.emplace(true,320,180,false,title,std::filesystem::path{},desktopRendering);
            } catch (const std::runtime_error&) {
                reportGraphicsAdapters(nullptr);
                throw;
            }
            const auto driver=platform->graphicsDriver();
            std::cout<<"Apex Relay GPU "<<driver.renderer<<'\n'<<graphicsApiName(driver)<<'\n'<<driver.version<<'\n';
            reportGraphicsSelection(std::cout,*platform,driver);
#ifdef __linux__
            if (mode=="--graphics-check" && !desktopGraphicsReady(driver,true,std::cerr)) return 30;
#endif
            rf::gfx::Renderer renderer(*platform,rf::gfx::GraphicsSettings::minimal());
            reportGraphicsCapabilities(renderer.capabilities());
            reportGraphicsAdapters(&*platform);
            return 0;
        }
        if ((mode=="--backend-info" || mode=="--verify-renderer") && argc==2) {
            rf::Platform platform(true,320,180,false,title,{},diagnosticRendering);
            if (mode=="--verify-renderer") {
                verifyRenderer(platform);
                return 0;
            }
            rf::gfx::Renderer renderer(platform,rf::gfx::GraphicsSettings::minimal());
            reportGraphicsDriver(platform,renderer);
            return 0;
        }
        const bool rtxProfile=mode=="--rtx-profile",rasterProfile=mode=="--raster-profile";
        const bool max30Profile=mode=="--max30-profile";
        const bool minimalProfile=mode=="--minimal-profile";
        const bool maxProfile=mode=="--max-profile" || rtxProfile || rasterProfile || max30Profile;
        const bool routeProfile=minimalProfile || maxProfile || mode=="--route-profile";
        const bool nightReference=mode=="--night-reference" ||
            mode=="--district-reference" || mode=="--road-reference" || mode=="--architecture-reference" || mode=="--streetscape-reference";
        const bool capture=mode=="--capture",profile=mode=="--render-profile",
            cinema=mode=="--capture-loading",workshop=mode=="--capture-workshop",newCar=mode=="--capture-car",career=mode=="--capture-career",
            verifySession=mode=="--verify-session",verifyCityUpdate=mode=="--verify-city-update" ||
            mode=="--verify-highway-barriers" || mode=="--verify-network" || mode=="--verify-network-map" || mode=="--benchmark-map" || mode=="--verify-stadium" || mode=="--verify-materials" || mode=="--verify-southhaven" || mode=="--verify-freight" ||
            mode=="--verify-driving-hud" || mode=="--verify-northstar-entry" || mode=="--verify-speedway" || mode=="--verify-condition",
            captureFleet=mode=="--capture-fleet";
        const bool diagnostic=drive || capture || profile || routeProfile || nightReference || cinema || workshop || newCar || career ||
            verifySession || verifyCityUpdate || captureFleet;
        const bool routeSizedWindow=(routeProfile || nightReference) && argc==6 &&
            std::string_view(argv[3])=="--size" && std::string_view(argv[5])=="--windowed";
        const bool driveScreen=drive && !driveOffscreen;
        const bool driveFullscreen=driveScreen && !driveWindow && driveSize.empty();
        const bool diagnosticWindow=driveScreen || routeSizedWindow || (diagnostic && argc==4 && std::string_view(argv[3])=="--windowed");
        const bool captureModel=newCar && argc==5 && std::string_view(argv[3])=="--model";
        auto capturedCar=productionCar;
        if (captureModel) {
            const auto selected=std::ranges::find_if(playableCars,[&](auto car) {
                return vehicleAssetStem(car)==std::string_view(argv[4]);
            });
            if (selected==playableCars.end()) {
                std::cerr<<"Unknown playable car "<<argv[4]<<'\n';
                return 2;
            }
            capturedCar=*selected;
        }
        const bool captureSize=(capture || profile || routeProfile || nightReference || cinema || workshop || newCar ||
            verifyCityUpdate || captureFleet) &&
            (argc==5 || routeSizedWindow) && std::string_view(argv[3])=="--size";
        const bool fullHd=minimalProfile || maxProfile;
        int width=verifySession?480:fullHd?1920:capture || verifyCityUpdate?1024:1280;
        int height=verifySession?270:fullHd?1080:capture || verifyCityUpdate?576:720;
        bool sizeValid=true;
        if (captureSize || !driveSize.empty()) {
            const std::string_view size=drive?driveSize:std::string_view(argv[4]);
            const auto space=size.find('x');
            const auto parse=[](std::string_view value,int& result) {
                const auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),result);
                return error==std::errc{} && end==value.data()+value.size();
            };
            sizeValid=space!=size.npos && parse(size.substr(0,space),width) && parse(size.substr(space+1),height) &&
                width>=320 && width<=3840 && height>=180 && height<=2160;
        }
        if (drive && (!sizeValid || width<960 || height<540)) {
            std::cerr<<"Use --size WIDTHxHEIGHT from 960x540 to 3840x2160.\n";
            return 2;
        }
        if (argc>1 && !legacyGarageFlag && !tracePerformance && !drive && (!diagnostic || (verifySession?argc!=2:argc!=3 && !diagnosticWindow && !captureSize && !captureModel) || !sizeValid)) {
            std::cerr<<"Usage: apex-relay [--version | --capture DIRECTORY | --render-profile DIRECTORY] [--windowed]\n"
                "       apex-relay --drive-benchmark DIRECTORY --preset minimal|performance|high|max [--car MODEL] [--time route|day|night] [--weather clear|overcast|showers|heavy-rain|sea-fog] [--windowed | --offscreen] [--size WIDTHxHEIGHT] [--fixed-step | --sampled | --seconds N] [--preset-scale | --native] [--snapshot]\n"
                "       apex-relay --render-profile DIRECTORY [--size WIDTHxHEIGHT | --windowed]\n"
                "       apex-relay --minimal-profile DIRECTORY [--size WIDTHxHEIGHT] [--windowed]\n"
                "       apex-relay --max-profile DIRECTORY [--size WIDTHxHEIGHT] [--windowed]\n"
                "       apex-relay --raster-profile DIRECTORY [--size WIDTHxHEIGHT] [--windowed]\n"
                "       apex-relay --rtx-profile DIRECTORY [--size WIDTHxHEIGHT] [--windowed]\n"
                "       apex-relay --max30-profile DIRECTORY [--size WIDTHxHEIGHT] [--windowed]\n"
                "       apex-relay --route-profile DIRECTORY [--size WIDTHxHEIGHT] [--windowed]\n"
                "       apex-relay --streetscape-reference DIRECTORY [--size WIDTHxHEIGHT] [--windowed]\n"
                "       apex-relay --architecture-reference DIRECTORY [--size WIDTHxHEIGHT] [--windowed]\n"
                "       apex-relay --road-reference DIRECTORY [--size WIDTHxHEIGHT] [--windowed]\n"
                "       apex-relay --district-reference DIRECTORY [--size WIDTHxHEIGHT] [--windowed]\n"
                "       apex-relay --night-reference DIRECTORY [--size WIDTHxHEIGHT] [--windowed]\n"
                "       apex-relay --capture-loading DIRECTORY [--size WIDTHxHEIGHT]\n"
                "       apex-relay --capture-workshop DIRECTORY [--size WIDTHxHEIGHT | --windowed]\n"
                "       apex-relay --capture-car DIRECTORY [--model CAR | --size WIDTHxHEIGHT | --windowed]\n"
                "       apex-relay --capture-career DIRECTORY [--windowed]\n"
                "       apex-relay --capture-fleet DIRECTORY [--size WIDTHxHEIGHT | --windowed]\n"
                "       apex-relay --gpu-info | --graphics-check\n"
                "       apex-relay --diagnose-fps DIRECTORY\n"
                "       apex-relay --backend-info\n"
                "       apex-relay --verify-renderer\n"
                "       apex-relay --verify-session\n"
                "       apex-relay --verify-northstar-entry DIRECTORY [--size WIDTHxHEIGHT | --windowed]\n"
                "       apex-relay --verify-condition DIRECTORY [--size WIDTHxHEIGHT | --windowed]\n"
                "       apex-relay --verify-speedway DIRECTORY [--size WIDTHxHEIGHT | --windowed]\n"
                "       apex-relay --verify-driving-hud DIRECTORY [--size WIDTHxHEIGHT | --windowed]\n"
                "       apex-relay --verify-network DIRECTORY [--size WIDTHxHEIGHT | --windowed]\n"
                "       apex-relay --verify-materials DIRECTORY [--size WIDTHxHEIGHT | --windowed]\n"
                "       apex-relay --verify-stadium DIRECTORY [--size WIDTHxHEIGHT | --windowed]\n"
                "       apex-relay --verify-southhaven DIRECTORY [--size WIDTHxHEIGHT | --windowed]\n"
                "       apex-relay --verify-freight DIRECTORY [--size WIDTHxHEIGHT | --windowed]\n"
                "       apex-relay --benchmark-map DIRECTORY [--size WIDTHxHEIGHT | --windowed]\n"
                "       apex-relay --verify-network-map DIRECTORY [--size WIDTHxHEIGHT | --windowed]\n"
                "       apex-relay --verify-highway-barriers DIRECTORY [--size WIDTHxHEIGHT | --windowed]\n"
                "       apex-relay --verify-city-update DIRECTORY [--size WIDTHxHEIGHT | --windowed]\n";
            return 2;
        }
        struct DiagnosticProfile {
            std::filesystem::path directory;
            ~DiagnosticProfile() {
                if (directory.empty()) return;
                std::error_code error;
                std::filesystem::remove_all(directory,error);
            }
        } scratch;
        if (verifySession || verifyCityUpdate) {
            const auto leaf="apex-relay-checkpoint-"+std::to_string(Clock::now().time_since_epoch().count())+
                "-"+std::to_string(std::random_device{}());
            const auto path=std::filesystem::temp_directory_path()/leaf;
            if (!std::filesystem::create_directory(path)) throw std::runtime_error("Could not create session test profile");
            scratch.directory=path;
        }
        const bool interactive=!diagnostic;
        const auto install=rf::executableDirectory();
        const auto data=verifySession || verifyCityUpdate?scratch.directory:diagnostic?std::filesystem::path{}:userData();
        auto prefs=loadPreferences(data);
        // Keep the benchmark read-only and use the standard benchmark tune.
        if (drive) {
            const auto directory=userData();
            const auto profilePrefs=loadPreferences(directory);
            prefs.menu.screenshotFormat=profilePrefs.menu.screenshotFormat;
            prefs.menu.units=profilePrefs.menu.units;
            if (driveScreen) {
                prefs.menu.audio.master=profilePrefs.menu.audio.master;
                prefs.menu.audio.radio=profilePrefs.menu.audio.radio;
                prefs.menu.radioOn=profilePrefs.menu.radioOn;
                prefs.menu.radioMuted=profilePrefs.menu.radioMuted;
            }
            if (!haveCar)
                driveConfig.scenario.model=benchmarkCar(directory,profilePrefs.savedModel,driveConfig.scenario.model);
            prefs.menu.model=driveConfig.scenario.model;
        }
        const auto rendering=interactive || diagnosticWindow?desktopRendering:diagnosticRendering;
        rf::Platform platform(!interactive&&!diagnosticWindow,width,height,driveFullscreen || (interactive&&prefs.menu.fullscreen),
                              driveScreen?"Apex Relay  |  Glassport benchmark  |  Esc to stop":title,{},rendering);
        if (driveScreen && !platform.window)
            throw std::runtime_error("A desktop display is required for the on-screen benchmark");
        const auto driver=platform.graphicsDriver();
        const bool software=driver.isSoftware();
        if ((rtxProfile || max30Profile) && (software || driver.path!=rf::GraphicsPath::Direct3D12))
            throw std::runtime_error(std::string(mode)+" requires native Direct3D 12 on NVIDIA hardware with DXR 1.1. "
                                     "Use --max-profile to measure native Max on this renderer.");
        if (interactive || diagnosticWindow) {
            std::clog<<"Apex Relay GPU "<<driver.renderer<<'\n'<<driver.version<<'\n';
            reportGraphicsSelection(std::clog,platform,driver);
        }
#ifdef __linux__
        // Includes benchmarks started in the menu and by the Python launcher.
        // Keep explicit offscreen diagnostics usable on headless test hosts.
        if ((interactive || driveScreen) && !desktopGraphicsReady(driver,false,std::cerr)) return 30;
        if (driveOffscreen && software)
            std::clog<<"Apex Relay: offscreen CPU diagnostic on "<<driver.renderer<<".\n";
#endif
        const std::vector<std::filesystem::path> packages{
            install/"relay-world.pak",install/"relay-game.pak",install/"relay-vehicles.pak"};
        const auto assetRoot=install/"assets";
        const bool looseVehicle=std::filesystem::is_regular_file(
            assetRoot/"vehicles"/(std::string(vehicleAssetStem(productionCar))+".glb"));
        if (!looseVehicle && std::any_of(packages.begin(),packages.end(),[](const auto& pack) {
                return std::filesystem::exists(pack);
            })) {
            for (const auto& pack:packages)
                if (!std::filesystem::is_regular_file(pack))
                    throw std::runtime_error("Missing runtime package "+pack.filename().string());
            jsd::mountAssetPackages(assetRoot,packages,{'A','R','P','A','K','M','1',0});
        }
        setWindowIcon(platform.window);
        if (prefs.adaptivePerformance && software)
            prefs.menu.graphics=relay::graphics(relay::GraphicsPreset::Performance,relay::PerformanceTier::Software);
        if (drive) {
            prefs.adaptivePerformance=false;
            prefs.menu.graphics=graphics(*drivePreset,software?PerformanceTier::Software:PerformanceTier::Accelerated);
            auto& settings=prefs.menu.graphics.renderer;
            settings.renderScale=driveConfig.initialScale(*drivePreset,settings.renderScale,platform.height);
            settings.gpuProfiling=true;
            settings.gpuTargetHz=0;
            settings.frameInterpolation=false;
            prefs.menu.vsync=false;
        }
        if (profile || routeProfile || verifyCityUpdate) {
            if (maxProfile) {
                // Use the same quality ceiling and shader configuration from startup
                // through measurement, even when the host only has a CPU renderer.
                prefs.menu.graphics=relay::graphics(relay::GraphicsPreset::Max);
                prefs.menu.graphics.renderer.renderScale=1.f;
                prefs.menu.graphics.renderer.frameInterpolation=false;
            } else if (minimalProfile) prefs.menu.graphics=relay::graphics(relay::GraphicsPreset::Minimal);
            else if (!software) prefs.menu.graphics=relay::graphics(relay::GraphicsPreset::High);
            prefs.adaptivePerformance=false;
            prefs.menu.graphics.renderer.gpuProfiling=profile || routeProfile;
            if (!minimalProfile) prefs.menu.graphics.renderer.gpuTargetHz=max30Profile?30:0;
            prefs.menu.vsync=false;
        }
#ifdef _WIN32
        if (interactive)
#else
        if (interactive && prefs.menu.resolution.width>0 && !applyDisplay(platform,prefs.menu.resolution,prefs.menu.fullscreen))
#endif
            prefs.menu.resolution=prefs.menu.selectedResolution={};
        std::optional<LoadingScreen> loadingScreen;
        if (interactive || driveScreen) {
            loadingScreen.emplace(platform,driveScreen?jsd::utf8_path(argv[2]):data);
            loadingScreen->screenshots().setFormat(prefs.menu.screenshotFormat);
            loadingScreen->begin("Starting Apex Relay",true);
        }
        // Asset packages are mounted and preferences resolved. Start the very
        // first car while the host prepares audio, shaders, the UI and world.
        Scene::OpeningCar firstCar;
        if (interactive || driveScreen) {
            firstCar.model=availableModel(prefs.menu.model);
            if (rf::availableHardwareThreads()>1u)
                firstCar.asset=std::async(std::launch::async|std::launch::deferred,
                                          &VehicleArt::prepareAsset,firstCar.model);
        }
        const auto startupProgress=[&](std::string_view phase,float amount) {
            if (loadingScreen) loadingScreen->update(phase,driveScreen?BenchmarkLoading::startup(amount):amount);
        };
        const auto shaderProgress=[&](const rf::gfx::ShaderBuildProgress& step,float start,float progressSpan) {
            if (!loadingScreen) return;
            const float fraction=step.planned?float(step.completed)/float(step.planned):0.f;
            startupProgress(step.phase,start+progressSpan*std::clamp(fraction,0.f,1.f));
        };
        startupProgress("Starting audio",.05f);
        relay::RacingAudio audio;
        audio.setMaster(relay::audioGain(prefs.menu.audio.master));
        rf::gfx::RendererStartup startup;
        // Game and live benchmark prime the selected driving path. Diagnostics
        // and captures can still exercise every variant. Software keeps its
        // original synchronous startup and lazy optional passes.
        const bool drivingStartup=interactive || driveScreen || drive;
        startup.warmup=(software || drivingStartup)?rf::gfx::ShaderWarmup::Driving:rf::gfx::ShaderWarmup::All;
        startup.deferOptionalWarmup=drivingStartup && !software;
        if (loadingScreen) startup.progress=[&](const auto& step) { shaderProgress(step,.08f,.64f); };
        if (capture) startup.progress=[](const auto& progress) {
            if (progress.phase=="Graphics ready")
                std::cout<<progress.completed<<" startup shader programs ready ("<<progress.compiled
                    <<" compiled, "<<progress.cached<<" restored)"<<std::endl;
        };
        rf::gfx::Renderer renderer(platform,prefs.menu.graphics.renderer,std::move(startup));
        if (rtxProfile || max30Profile) {
            reportGraphicsCapabilities(renderer.capabilities());
            if (!supportsRtxProfile(renderer.capabilities()))
                throw std::runtime_error("The selected adapter cannot run "+std::string(mode)+". "
                                         "Use --gpu-info to check NVIDIA DXR 1.1 support or --max-profile for native Max.");
        }
        prefs.menu.graphicsTier=relay::performanceTier(renderer.capabilities(),software);
        if (prefs.adaptivePerformance) {
            prefs.menu.graphics=relay::graphics(relay::GraphicsPreset::Performance,prefs.menu.graphicsTier);
            renderer.setSettings(prefs.menu.graphics.renderer);
        }
        startupProgress("Loading interface",.74f);
        Interface ui(renderer,install/"assets");
        ui.setUnits(prefs.menu.units);
        std::optional<PerformanceTrace> trace;
        if (tracePerformance) trace.emplace(platform,jsd::utf8_path(argv[2]));
        Game game(platform,renderer,audio,ui,data,std::move(prefs));
        std::optional<drive::Itinerary> itinerary;
        if (interactive) game.startInteractive(trace?&*trace:nullptr,*loadingScreen,std::move(firstCar));
        else if (drive) itinerary.emplace(game.beginBenchmark(driveConfig,std::move(firstCar),driveScreen));
        if (loadingScreen || (drive && !software)) {
            if (!loadingScreen || !loadingScreen->skipRequested()) {
                struct YieldOptionalShaders {};
                const auto deadline=Clock::now()+optionalShaderBudget;
                try {
                    renderer.warmupDeferredShaders([&](const auto& step) {
                        shaderProgress(step,.77f,.15f);
                        if (interactive) game.preloadMenuCity();
                        else if (driveScreen) game.serviceBenchmarkPreload(driveConfig.scenario.model);
                        // Finish priming the selected effects once on cacheable
                        // drivers. A skip still yields immediately. Do not spend
                        // an unbounded interval on a non-persistent backend.
                        if (step.completed<step.planned &&
                            ((loadingScreen && loadingScreen->skipRequested()) ||
                             (!step.caching && Clock::now()>=deadline)))
                            throw YieldOptionalShaders{};
                    });
                } catch (const YieldOptionalShaders&) {
                    // The renderer can compile the remaining optional programs when needed.
                }
            }
            if (interactive) {
                game.preloadMenuCity();
                game.openShowroom();
            }
            const auto& cache=renderer.shaderCacheStatistics();
            if (cache.enabled || cache.compiled || cache.loaded)
                std::clog<<"Apex Relay shader startup  "<<cache.loaded<<" restored, "
                    <<cache.compiled<<" compiled, "<<cache.stored<<" stored, "
                    <<cache.rejected<<" rejected ("<<cache.loadMilliseconds<<" ms restore, "
                    <<cache.compileMilliseconds<<" ms compile)\n";
            startupProgress("Loading game data",.94f);
        }
        if (drive) {
            try {
                game.driveBenchmark(jsd::utf8_path(argv[2]),*drivePreset,driveConfig,*itinerary,launched,
                                    loadingScreen?&*loadingScreen:nullptr);
            } catch (const jsd::shell::StartupCancelled&) {
                std::cout<<"Drive cancelled. No complete result was recorded.\n";
                return 130;
            }
            return 0;
        }
        if (verifySession) {
            game.verifySession();
            return 0;
        }
        if (verifyCityUpdate) {
            const auto focus=mode=="--benchmark-map"?Game::CityCheck::BenchmarkMap:
                mode=="--verify-network-map"?Game::CityCheck::NetworkMap:
                mode=="--verify-network"?Game::CityCheck::Network:
                mode=="--verify-stadium"?Game::CityCheck::Stadium:
                mode=="--verify-materials"?Game::CityCheck::Materials:
                mode=="--verify-southhaven"?Game::CityCheck::Southhaven:
                mode=="--verify-freight"?Game::CityCheck::Freight:
                mode=="--verify-highway-barriers"?Game::CityCheck::Barriers:
                mode=="--verify-driving-hud"?Game::CityCheck::DrivingHud:
                mode=="--verify-condition"?Game::CityCheck::Condition:
                mode=="--verify-speedway"?Game::CityCheck::Speedway:
                mode=="--verify-northstar-entry"?Game::CityCheck::Entry:Game::CityCheck::Complete;
            game.verifyCityUpdate(jsd::utf8_path(argv[2]),focus);
            return 0;
        }
        if (career) {
            game.captureCareer(jsd::utf8_path(argv[2]));
            return 0;
        }
        if (cinema) {
            game.captureLoading(jsd::utf8_path(argv[2]));
            return 0;
        }
        if (workshop) {
            game.captureWorkshop(jsd::utf8_path(argv[2]));
            return 0;
        }
        if (captureFleet) {
            game.captureFleet(jsd::utf8_path(argv[2]));
            return 0;
        }
        if (newCar) {
            game.captureCar(jsd::utf8_path(argv[2]),capturedCar);
            return 0;
        }
        if (profile) {
            game.captureRenderProfile(jsd::utf8_path(argv[2]));
            return 0;
        }
        if (routeProfile) {
            const auto route=max30Profile?RouteProfile::Max30:rtxProfile?RouteProfile::Rtx:rasterProfile?RouteProfile::Raster:
                maxProfile?RouteProfile::Max:minimalProfile?RouteProfile::Minimal:RouteProfile::Standard;
            game.captureRouteProfile(jsd::utf8_path(argv[2]),route);
            return 0;
        }
        if (nightReference) {
            game.captureNightReference(jsd::utf8_path(argv[2]),mode=="--district-reference",mode=="--road-reference",mode=="--architecture-reference",
                mode=="--streetscape-reference");
            return 0;
        }
        if (capture) {
            game.capture(jsd::utf8_path(argv[2]));
            return 0;
        }
        loadingScreen->update("Opening main menu",1.f,true);
        Controls controls(platform);
        DrivingFrames frames(controls);
        const bool overlap=pipelineEnabled();
        auto previous=Clock::now();
        for (;;) {
            const auto now=Clock::now();
            const double seconds=std::chrono::duration<double>(now-previous).count();
            previous=now;
            if (trace) trace->observeInterval(seconds);
            const auto& slot=frames.acquire(game.canOrbit(),game.drivingView(),game.mapOpen());
            if (!game.frame(slot.seconds,slot.input,overlap?&frames:nullptr)) return 0;
            if (platform.width<=0 || platform.height<=0) SDL_Delay(16);
            else if (!game.drivingView()) SDL_Delay(1);
        }
    } catch (const jsd::shell::StartupCancelled&) {
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<"Apex Relay: "<<e.what()<<'\n';
        return 1;
    }
}

} // namespace relay::app
