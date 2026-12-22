#include "game.hpp"
#include "load_progress.hpp"
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <jsd/filesystem.hpp>
#include <locale>
#include <sstream>

namespace relay::app {

namespace {
constexpr unsigned benchmarkWarmup=9, benchmarkFrames=19;
}

void Game::beginBenchmark() {
    const auto& route=layout_.track(Venue::River);
    const auto bridge=route.project(cityLayout().junctions()[foundryWestJunction].position).s;
    prepareCity(route.at(bridge-30.f).position,nullptr,300.f);
    benchmark_=std::make_unique<CityBenchmark>(scene_.cityArt());
    prepareCity(std::nullopt,&benchmark_->race());
    benchmarkTelemetry_.emplace(platform_);
    platform_.dimensions();
    benchmarkSize_={platform_.width,platform_.height};
    scene_.setViewport(benchmarkSize_.width,benchmarkSize_.height);
    benchmarkSync_=platform_.window && menu_.vsync && platform_.setVSync(false);
    show(Screen::GraphicsTest);
}
void Game::startBenchmark() {
    beginBenchmark();
    benchmarkSearch_={};
    prepareBenchmarkLevel();
}
void Game::prepareBenchmarkLevel() {
    const auto level=calibrationLevels[benchmarkSearch_.level()];
    auto settings=level.options(menu_.graphicsTier);
    settings.renderer.gpuTargetHz=0;
    settings.renderer.frameInterpolation=false;
    settings.renderer.gpuProfiling=false;
    renderer_.setSettings(settings.renderer);
    scene_.setGraphics(settings);
    benchmarkEffects_.configure(settings.particles,settings.decals,level.preset==GraphicsPreset::Minimal);
    benchmarkTitle_=std::string(presetName(level.preset))+"  /  "+
        std::to_string(int(std::lround(settings.renderer.renderScale*100.f)))+"% scale";
    benchmarkLight_=benchmarkFrame_=0;
    benchmarkSamples_={};
    benchmarkEffects_.clear();
    scene_.cameraCut();
}
void Game::renderBenchmark(std::ostream* trace,bool screenshot) {
    if (benchmarkSize_!=DisplaySize{platform_.width,platform_.height}) {
        endBenchmark(true);
        menu_.status="Display size changed. Restart the benchmark.";
        return;
    }
    constexpr float dt=1.f/24.f;
    constexpr std::array pathStations{.48,3.92,6.61};
    const unsigned frame=benchmarkFrame_++;
    if (frame==0 && benchmarkLight_==0 && trace)
        std::cout<<"Testing "<<benchmarkTitle_<<std::endl;
    // Visit the full measured route while shaders and tiles warm up, then retrace it for timing.
    const bool warming=frame<benchmarkWarmup;
    const double station=warming?double(frame)*double(benchmarkFrames-1u)/double(benchmarkWarmup-1u):
        double(frame-benchmarkWarmup);
    if (frame==benchmarkWarmup) scene_.cameraCut();
    benchmark_->move(pathStations[benchmarkLight_]+station*double(dt),benchmarkLights[benchmarkLight_]);
    benchmarkEffects_.update(benchmark_->race(),{},dt);

    const auto measure=[&] {
        const auto begin=Clock::now();
        scene_.race(benchmark_->race(),benchmarkEffects_,CameraView::Chase,1.f,dt);
        renderer_.render();
        renderer_.waitForGpu();
        return std::chrono::duration<double>(Clock::now()-begin).count();
    };
    double wall=measure();
    auto& segment=benchmarkSamples_[benchmarkLight_];
    if (!warming) {
        if (segment.count()>=4 && wall>.12 && wall*1000.>segment.medianAndP95()[0]*5.) {
            // Sample the same pose again if a cold driver variant interrupted the run.
            // A repeat stall remains in the measurements.
            const double repeated=measure();
            if (repeated<wall*.50) wall=repeated;
        }
        const auto usage=benchmarkTelemetry_->sample(frame+1u==benchmarkFrames+benchmarkWarmup);
        segment.add(wall,renderer_.statistics(),usage);
        if (trace) {
            const auto label="Level "+std::to_string(benchmarkSearch_.level()+1u)+" / "+benchmarkNames[benchmarkLight_];
            BenchmarkSamples::csvFrame(*trace,label,unsigned(segment.count()),wall,renderer_.statistics(),usage);
        }
    }
    if (platform_.window) {
        const float fraction=float(benchmarkFrame_)/float(benchmarkFrames+benchmarkWarmup);
        const float progress=(float(benchmarkLight_)+fraction)/float(benchmarkLights.size());
        presentBenchmark(progress,segment.readout(),benchmarkFrames,screenshot);
    }
    // Extremely slow hosts can finish after eight samples at the same route positions.
    if (segment.count()<benchmarkFrames && (segment.count()<8 || segment.seconds()<2.25)) return;
    if (++benchmarkLight_<benchmarkLights.size()) {
        benchmarkFrame_=0;
        scene_.cameraCut();
        benchmarkEffects_.clear();
        return;
    }
    BenchmarkFrameTimes slowest{};
    for (const auto& measured:benchmarkSamples_) {
        const auto [median,p95]=measured.medianAndP95();
        slowest.median=std::max(slowest.median,median);
        slowest.p95=std::max(slowest.p95,p95);
    }
    benchmarkSearch_.measured(slowest);
    if (benchmarkSearch_.finished()) endBenchmark(false);
    else prepareBenchmarkLevel();
}
void Game::endBenchmark(bool cancelled) {
    if (!cancelled) {
        const auto index=benchmarkSearch_.level();
        const auto level=calibrationLevels[index];
        const auto measured=*benchmarkSearch_.trials()[index];
        const auto target=benchmarkSearch_.targetHz();
        menu_.graphics=level.options(menu_.graphicsTier);
        if (menu_.graphics.renderer.gpuTargetHz)
            menu_.graphics.renderer.gpuTargetHz=int(target);
        const bool fit=measured.fits(target);
        char timing[96];
        std::snprintf(timing,sizeof(timing),"Slowest section %.1f ms median / %.1f ms p95",measured.median,measured.p95);
        menu_.benchmark={std::string(presetName(level.preset))+" at "+
            std::to_string(int(std::lround(menu_.graphics.renderer.renderScale*100.f)))+"% scale",
            timing,fit?"Target "+std::to_string(target)+" FPS":"Fastest tested setup / 30 FPS target missed"};
        savePrefs();
    }
    restoreBenchmark(Screen::Graphics);
    focus_=1;
}
void Game::restoreBenchmark(Screen previous) {
    if (benchmarkSync_) platform_.setVSync(true);
    benchmarkSync_=false;
    benchmark_.reset();
    benchmarkTelemetry_.reset();
    benchmarkEffects_.clear();
    frameRate_.reset();
    setGraphics();
    show(previous);
}
std::filesystem::path benchmarkDirectory() {
    const auto install=rf::executableDirectory();
    auto game=install;
    for (auto path=install;!path.empty() && path!=path.parent_path();path=path.parent_path()) {
        std::error_code error;
        if (std::filesystem::is_regular_file(path/"VERSION",error) &&
            std::filesystem::is_regular_file(path/"ENGINE_VERSION",error)) {
            game=path;
            break;
        }
    }
    using namespace std::chrono;
    const auto now=floor<seconds>(system_clock::now());
    const auto day=floor<days>(now);
    const year_month_day date{day};
    const hh_mm_ss clockTime{now-day};
    std::ostringstream name;
    name.imbue(std::locale::classic());
    name<<std::setfill('0')<<std::setw(4)<<int(date.year())<<'-'<<std::setw(2)<<unsigned(date.month())<<'-'
        <<std::setw(2)<<unsigned(date.day())<<'T'<<std::setw(2)<<clockTime.hours().count()<<std::setw(2)
        <<clockTime.minutes().count()<<std::setw(2)<<clockTime.seconds().count()<<'Z';
    const auto root=game/"benchmarks";
    const auto stamp=name.str();
    std::filesystem::create_directories(root);
    auto directory=root/stamp;
    for (unsigned suffix=1;!std::filesystem::create_directory(directory);++suffix)
        directory=root/(stamp+"-"+std::to_string(suffix));
    return directory;
}
void Game::startBenchmarkSuite(const std::filesystem::path& out) {
    try {
        beginBenchmark();
        benchmarkSuite_.emplace(out.empty()?benchmarkDirectory():out,benchmarkSize_,menu_.graphicsTier);
        menu_.status.clear();
        prepareBenchmarkPass();
    } catch (const std::exception& error) {
        if (benchmarkSuite_) finishBenchmarkSuite("Failed",false);
        else if (benchmark_) restoreBenchmark(Screen::Title);
        menu_.status="Could not start the graphics benchmark. See the console for details.";
        std::cerr<<"Apex Relay benchmark: "<<error.what()<<'\n';
    }
}
void Game::prepareBenchmarkPass() {
    const auto pass=benchmarkPass(benchmarkSuite_->completed());
    auto options=graphics(pass.preset,menu_.graphicsTier);
    options.renderer.gpuTargetHz=0;
    options.renderer.frameInterpolation=false;
    options.renderer.gpuProfiling=false;
    renderer_.setSettings(options.renderer);
    scene_.setGraphics(options);
    benchmarkEffects_.configure(options.particles,options.decals,pass.preset==GraphicsPreset::Minimal);
    benchmarkEffects_.clear();
    scene_.cameraCut();
    benchmarkFrame_=0;
    benchmarkTitle_=std::to_string(benchmarkSuite_->completed()+1u)+"/"+std::to_string(benchmarkSuitePasses)+"  "+pass.label();
    std::clog<<"Apex Relay benchmark "<<benchmarkTitle_<<std::endl;
}
bool Game::renderBenchmarkPass(bool screenshot) {
    if (benchmarkSize_!=DisplaySize{platform_.width,platform_.height}) {
        finishBenchmarkSuite("Display resized",false);
        menu_.status="Display size changed. Restart the benchmark.";
        return false;
    }
    try {
        constexpr float dt=1.f/24.f;
        auto& report=*benchmarkSuite_;
        const auto pass=benchmarkPass(report.completed());
        const auto sampling=report.sampling();
        const unsigned totalFrames=sampling.warmup+sampling.frames;
        const unsigned frame=benchmarkFrame_++;
        const bool measured=frame>=sampling.warmup;
        const bool last=benchmarkFrame_==totalFrames;
        constexpr double routeSeconds=double(hardwareBenchmarkSampling.frames-1u)*dt;
        const double routeTime=measured?routeSeconds*double(frame-sampling.warmup)/double(sampling.frames-1u):0.;
        const auto sceneTime=120.+double(std::min(frame,sampling.warmup))*dt+routeTime;
        benchmark_->move(3.1+routeTime,pass.weather(sceneTime));

        const auto begin=Clock::now();
        benchmarkEffects_.update(benchmark_->race(),{},dt);
        scene_.race(benchmark_->race(),benchmarkEffects_,CameraView::Chase,1.f,dt);
        renderer_.render();
        renderer_.waitForGpu();
        const double elapsed=std::chrono::duration<double>(Clock::now()-begin).count();
        if (measured) report.sample(elapsed,renderer_.statistics(),benchmarkTelemetry_->sample(last));

        const auto readout=platform_.window?report.readout():BenchmarkReadout{};
        if (last) report.savePass();
        if (platform_.window) {
            const float progress=(float(report.completed())+(last?0.f:
                float(benchmarkFrame_)/float(totalFrames)))/float(benchmarkSuitePasses);
            presentBenchmark(progress,readout,sampling.frames,screenshot);
        }
        if (last) {
            if (report.completed()==benchmarkSuitePasses) return finishBenchmarkSuite("Complete",true);
            prepareBenchmarkPass();
        }
    } catch (const std::exception& error) {
        finishBenchmarkSuite("Failed",false);
        menu_.status="Benchmark interrupted. See the console for details.";
        std::cerr<<"Apex Relay benchmark: "<<error.what()<<'\n';
    }
    return false;
}
void Game::presentBenchmark(float progress,const BenchmarkReadout& readout,unsigned frames,bool screenshot) {
    ui_.graphicsTest(benchmarkTitle_,progress);
    ui_.benchmarkStats(readout,frames);
    renderer_.end();
    if (screenshot) saveScreenshot();
    platform_.present();
}
bool Game::finishBenchmarkSuite(std::string_view outcome,bool complete) {
    const auto directory=benchmarkSuite_->directory();
    try {
        benchmarkSuite_->close();
        menu_.status=std::string(complete?"Benchmark complete. Summary saved to ":"Benchmark ended. Summary saved to ")+
            "benchmarks/"+jsd::path_utf8(directory.filename())+"/summary.csv";
        std::clog<<"Apex Relay benchmark "<<outcome<<" ("<<benchmarkSuite_->completed()<<'/'<<benchmarkSuitePasses
            <<") "<<jsd::path_utf8(directory)<<std::endl;
    } catch (const std::exception& error) {
        complete=false;
        menu_.status="Could not finish saving the benchmark summary. See the console for details.";
        std::cerr<<"Apex Relay benchmark: "<<error.what()<<'\n';
    }
    benchmarkSuite_.reset();
    restoreBenchmark(Screen::Title);
    focus_=TitleBenchmark;
    return complete;
}

void Game::captureBenchmark(const std::filesystem::path& out) {
    std::filesystem::create_directories(out);
    std::ofstream report(out/"benchmark.txt"),frames(out/"frames.csv");
    if (!report || !frames) throw std::runtime_error("Could not open the benchmark report");
    frames.imbue(std::locale::classic());
    frames<<std::setprecision(9);
    BenchmarkSamples::csvHeader(frames);
    const auto write=[&](std::string_view line) { report<<line<<std::endl; std::cout<<line<<std::endl; };
    write("Apex Relay " APEX_RELAY_VERSION " / JSD "+std::string(gfx::Version));
    write(renderer_.capabilities().renderer+" / "+renderer_.capabilities().version);
    write(std::to_string(platform_.width)+" x "+std::to_string(platform_.height)+" display");
    write("Automatic calibration on Foundry Bridge with three segments of the same drive");
    startBenchmark();
    if (!benchmark_) throw std::runtime_error(menu_.status);
    while (benchmark_) {
        pollLoadEvents(platform_);
        platform_.dimensions();
        renderBenchmark(&frames);
    }
    if (menu_.benchmark.empty()) throw std::runtime_error(menu_.status);
    renderer_.check();
    std::string error;
    if (!gfx::saveSettings(out/"graphics.ini",renderer_.settings().effective,error))
        throw std::runtime_error("Could not save benchmark graphics settings: "+error);
    write("");
    write("Recommended graphics");
    for (const auto& row:menu_.benchmark) write(row);
    write("");
    write("Measured candidates with the slowest segment median and p95 in milliseconds");
    for (unsigned i=0;i<calibrationLevels.size();++i) {
        const auto trial=benchmarkSearch_.trials()[i];
        if (!trial) continue;
        const auto level=calibrationLevels[i];
        const auto scale=level.options(menu_.graphicsTier).renderer.renderScale;
        char row[140];
        std::snprintf(row,sizeof(row),"Level %u / %s %d%% / %.2f ms median / %.2f ms p95",
            i+1u,presetName(level.preset).data(),int(std::lround(scale*100.f)),trial->median,trial->p95);
        write(row);
    }
    report.close();
    if (!report || !frames) throw std::runtime_error("Could not write the benchmark report");
}
void Game::captureBenchmarkSuite(const std::filesystem::path& out) {
    startBenchmarkSuite(out);
    bool complete=false;
    while (benchmarkSuite_) {
        try { pollLoadEvents(platform_); } catch (const jsd::shell::StartupCancelled&) {
            finishBenchmarkSuite("Cancelled",false);
            throw jsd::shell::StartupCancelled{};
        }
        platform_.dimensions();
        complete=renderBenchmarkPass();
    }
    if (!complete) throw std::runtime_error(menu_.status);
    renderer_.check();
}

} // namespace relay::app
