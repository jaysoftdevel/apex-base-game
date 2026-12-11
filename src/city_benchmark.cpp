#include <string>
#include "city_benchmark.hpp"
#include "city_layout.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <iomanip>
#include <jsd/project.hpp>
#include <limits>
#include <locale>
#include <ostream>
#include <stdexcept>
#include <system_error>
#include <utility>

#ifdef _WIN32
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#endif

namespace relay {
namespace {
constexpr float speed=25.f;
constexpr std::array presetFiles{"minimal","performance","high","max"};
constexpr std::array surfaceFiles{"dry","wet","raining"};
constexpr auto usageColumns=",cpu_usage_percent,gpu_usage_percent,ram_used_mib,ram_total_mib,vram_used_mib,vram_total_mib";

void csvUsage(std::ostream& out,const BenchmarkUsage& usage) {
    for (const auto& metric:{usage.cpuPercent,usage.gpuPercent,usage.ramUsedMiB,usage.ramTotalMiB,
                            usage.vramUsedMiB,usage.vramTotalMiB}) {
        out<<',';
        if (metric) out<<*metric;
    }
}

const char* presetFile(GraphicsPreset preset) {
    return presetFiles[std::ranges::find(graphicsPresets,preset)-graphicsPresets.begin()];
}

void reserveReport(const std::filesystem::path& directory) {
    std::filesystem::create_directories(directory);
    if (!std::filesystem::is_empty(directory))
        throw std::runtime_error("Choose a fresh benchmark output folder");
    const auto report=directory/"run.txt";
#ifdef _WIN32
    int file=-1;
    const int failure=_wsopen_s(&file,report.c_str(),_O_CREAT|_O_EXCL|_O_WRONLY,_SH_DENYRW,_S_IREAD|_S_IWRITE);
    if (!failure) _close(file);
#else
    const int file=open(report.c_str(),O_CREAT|O_EXCL|O_WRONLY,0666);
    const int failure=file<0?errno:0;
    if (!failure) close(file);
#endif
    if (failure==EEXIST) throw std::runtime_error("Choose a fresh benchmark output folder");
    if (failure) throw std::system_error(failure,std::generic_category(),"Could not create the benchmark report");
}

WeatherFrame weather(BenchmarkLight light,double seconds) {
    switch (light) {
    case BenchmarkLight::Day: return {Weather::Clear,seconds,13.f,.16f,0.f,.04f,.02f,{-1.8f,0,1.1f}};
    case BenchmarkLight::Night: return {Weather::Clear,seconds,23.f,.18f,0.f,.065f,.11f,{-1.8f,0,1.1f}};
    case BenchmarkLight::Rain: return {Weather::HeavyRain,seconds,16.5f,.94f,1.f,.46f,.97f,{5.2f,0,-2.1f}};
    }
    return {};
}
}

BenchmarkPass benchmarkPass(unsigned index) {
    return {graphicsPresets.at(index/6u),index%6u>=3u,BenchmarkSurface(index%3u)};
}
std::string BenchmarkPass::label() const {
    return std::string(presetName(preset))+"  /  "+(night?"Night":"Day")+"  /  "+
        surfaceFiles[unsigned(surface)];
}
std::string BenchmarkPass::fileStem() const {
    return std::string(presetFile(preset))+'-'+(night?"night":"day")+'-'+surfaceFiles[unsigned(surface)];
}
WeatherFrame BenchmarkPass::weather(double seconds) const {
    const float hour=night?22.75f:15.15f;
    switch (surface) {
    case BenchmarkSurface::Dry: return {Weather::Clear,seconds,hour,.14f,0.f,.036f,0.f,{-1.8f,0,1.1f}};
    case BenchmarkSurface::Wet: return {Weather::Clear,seconds,hour,.14f,0.f,.041f,.83f,{-1.8f,0,1.1f}};
    case BenchmarkSurface::Rain: return {Weather::HeavyRain,seconds,hour,.95f,1.f,.42f,1.f,{5.2f,0,-2.1f}};
    }
    return {};
}

CityBenchmark::CityBenchmark(const WorldArt& city)
    : race_(Venue::River,productionCar,{},2,initialGrid(),false,
        nonPlayerActorsEnabled?RaceGrid::Full:RaceGrid::Solo),
      start_(race_.track.project(cityLayout().junctions()[foundryWestJunction].position).s-122.f) {
    while (race_.countdown()>0.f) race_.tick(1.f/120.f,{},true);
    race_.takeImpacts();
    race_.addObstacles(city.obstacles);
    race_.addPromenade(city.promenade);
}

void CityBenchmark::move(double seconds,BenchmarkLight light) {
    move(seconds,weather(light,seconds+120.));
}
void CityBenchmark::move(double seconds,const WeatherFrame& conditions) {
    race_.setWeather(conditions);
    const float distance=start_+float(seconds)*speed;
    for (unsigned i=0;i<race_.racers.size();++i) {
        auto& racer=race_.racers[i];
        auto& car=racer.vehicle;
        const float station=distance+float(i/2u)*7.8f+(i%2u?2.9f:0.f);
        const float lateral=i%2u?2.10f:-2.05f;
        const auto point=race_.track.at(station);
        car.place(race_.world(),race_.track,station,lateral);
        car.state.velocity=point.tangent*speed;
        car.speed=speed;
        car.rpm=car.spec().redline*.60f;
        car.gear=3;
        car.throttle=.45f;
        car.bodyWetness=.70f*conditions.wetness;
        racer.progress.distance=station;
        racer.progress.projection={race_.track.wrap(station),lateral,0.f};
        for (unsigned j=0;j<car.wheels.size();++j) {
            auto& wheel=car.wheels[j];
            const float radius=car.spec().radius(j<2);
            wheel.angle=station/radius;
            wheel.steer=j<2?std::atan(car.spec().wheelbase*point.curvature):0.f;
            wheel.contact.y=race_.terrain().elevation(wheel.contact.x,wheel.contact.z);
            wheel.grounded=true;
            wheel.groundSpeed=speed;
            wheel.surface=race_.terrain().ground(wheel.contact.x,wheel.contact.z).material;
            wheel.hydroplaning=conditions.rain>.01f?.20f:0.f;
        }
    }
}

void BenchmarkSamples::add(double seconds,const gfx::Statistics& stats,const BenchmarkUsage& usage) {
    const double milliseconds=1000.*seconds;
    frameTimes_.push_back(milliseconds);
    totalMs_+=milliseconds;
    preparationMs_+=stats.preparationMilliseconds;
    calls_+=stats.drawCalls;
    triangles_+=stats.triangles;
    instanceUploads_+=stats.instanceUploads;
    instanceAllocations_+=stats.instanceBufferAllocations;
    textureBytes_=std::max(textureBytes_,stats.textureBytes);
    width_=stats.renderWidth;
    height_=stats.renderHeight;
    probes_=std::max(probes_,stats.activeReflectionProbes);
    meshCount_=std::max(meshCount_,stats.streamedMeshes);
    pendingMeshes_=std::max(pendingMeshes_,stats.pendingStreamedMeshes);
    meshBytes_=std::max(meshBytes_,stats.streamedMeshBytes);
    compressedBytes_=std::max(compressedBytes_,stats.compressedTextureBytes);
    meshUpload_=std::max(meshUpload_,stats.meshUploadBytes);
    mipUpload_=std::max(mipUpload_,stats.mipUploadBytes);
    virtualBytes_=std::max(virtualBytes_,stats.virtualTextureBytes);
    virtualPages_=std::max(virtualPages_,stats.virtualPages);
    virtualUploads_=std::max(virtualUploads_,stats.virtualPageUploads);
    const std::array lighting{stats.reflectionMilliseconds,stats.indirectMilliseconds,stats.probeMilliseconds,
        stats.geometryMilliseconds,stats.shadowMilliseconds,stats.baseLightingMilliseconds,stats.postMilliseconds};
    for (unsigned i=0;i<lighting.size();++i) if (lighting[i]>0.) {
        lightingMs_[i]+=lighting[i];
        ++lightingSamples_[i];
    }
    if (stats.gpuMilliseconds>0.) {
        gpuMs_+=stats.gpuMilliseconds;
        ++gpuSamples_;
    }
    tileReferences_+=stats.lightTileReferences;
    maxBudgetLevel_=std::max(maxBudgetLevel_,stats.gpuBudgetLevel);
    rays_|=stats.worldReflectionTracing;
    const auto average=[seconds](std::optional<double> sample,std::optional<double>& value,double& weight) {
        if (!sample || seconds<=0.) return;
        value=(value.value_or(0.)*weight+*sample*seconds)/(weight+seconds);
        weight+=seconds;
    };
    average(usage.cpuPercent,usage_.cpuPercent,cpuWeight_);
    average(usage.gpuPercent,usage_.gpuPercent,gpuWeight_);
    const auto peak=[](std::optional<double> sample,std::optional<double>& value) {
        if (sample) value=std::max(value.value_or(0.),*sample);
    };
    peak(usage.ramUsedMiB,usage_.ramUsedMiB);
    peak(usage.vramUsedMiB,usage_.vramUsedMiB);
    if (usage.ramTotalMiB) usage_.ramTotalMiB=usage.ramTotalMiB;
    if (usage.vramTotalMiB) usage_.vramTotalMiB=usage.vramTotalMiB;
}

std::vector<std::string> BenchmarkSamples::results(bool compact) const {
    if (empty()) return {};
    auto sorted=frameTimes_;
    std::sort(sorted.begin(),sorted.end());
    const auto count=sorted.size();
    const double median=(sorted[(count-1)/2]+sorted[count/2])*.5;
    const double p95=sorted[std::size_t(std::ceil(.95*double(count)))-1];
    const double p99=sorted[std::size_t(std::ceil(.99*double(count)))-1];
    char row[112];
    std::snprintf(row,sizeof(row),"%.1f FPS average (%zu frames)",1000.*double(count)/totalMs_,count);
    std::vector<std::string> lines{row};
    if (compact)
        std::snprintf(row,sizeof(row),"Median %.1f / p95 %.1f ms",median,p95);
    else
        std::snprintf(row,sizeof(row),"%.1f ms median / %.1f ms p95 / %.1f ms p99",median,p95,p99);
    lines.emplace_back(row);
    if (gpuSamples_)
        std::snprintf(row,sizeof(row),"%.2f ms prep / %.2f ms GPU",preparationMs_/double(count),gpuMs_/gpuSamples_);
    else
        std::snprintf(row,sizeof(row),"%.2f ms prep / GPU unavailable",preparationMs_/double(count));
    lines.emplace_back(row);
    std::snprintf(row,sizeof(row),"%llu draws / %llu triangles",static_cast<unsigned long long>(calls_/count),
        static_cast<unsigned long long>(triangles_/count));
    lines.emplace_back(row);
    std::snprintf(row,sizeof(row),"%.1f MiB textures (peak)",double(textureBytes_)/(1024.*1024.));
    lines.emplace_back(row);
    if (!compact) {
        std::snprintf(row,sizeof(row),"%u x %u internal resolution",width_,height_);
        lines.emplace_back(row);
        std::snprintf(row,sizeof(row),"%.1f instance uploads / %.1f storage allocations per frame",
            double(instanceUploads_)/count,double(instanceAllocations_)/count);
        lines.emplace_back(row);
    }
    const auto pass=[&](unsigned i) {
        char value[24];
        if (!lightingSamples_[i]) return std::string("n/a");
        std::snprintf(value,sizeof(value),"%.2f",lightingMs_[i]/double(lightingSamples_[i]));
        return std::string(value);
    };
    lines.emplace_back("SSR "+pass(0)+" / SSGI "+pass(1)+" ms");
    lines.emplace_back("Probes "+pass(2)+" ms / "+std::to_string(probes_)+" active max");
    if (compact) {
        lines.emplace_back("Geometry "+pass(3)+" / shadows "+pass(4)+" ms");
        lines.emplace_back("Base lighting "+pass(5)+" / post "+pass(6)+" ms");
    } else {
        lines.emplace_back("Geometry "+pass(3)+" / shadows "+pass(4)+" / base lighting "+pass(5)+" / post "+pass(6)+" ms");
        lines.emplace_back(std::to_string(tileReferences_/count)+" light-tile entries / GPU budget level "+
            std::to_string(maxBudgetLevel_)+" max / world rays "+(rays_?"on":"off"));
    }
    return lines;
}

std::array<double,2> BenchmarkSamples::medianAndP95() const {
    if (empty()) return {};
    auto sorted=frameTimes_;
    std::sort(sorted.begin(),sorted.end());
    const auto count=sorted.size();
    return {(sorted[(count-1)/2]+sorted[count/2])*.5,sorted[std::size_t(std::ceil(.95*double(count)))-1]};
}

void BenchmarkSearch::measured(BenchmarkFrameTimes measured) {
    trials_[level_]=measured;
    for (const unsigned target:{60u,30u}) {
        int best=-1;
        for (unsigned i=0;i<calibrationLevels.size();++i)
            if (trials_[i] && trials_[i]->fits(target)) best=int(i);
        int ceiling=int(calibrationLevels.size());
        for (int i=best+1;i<ceiling;++i)
            if (trials_[i]) ceiling=i;
        if (best+1<ceiling) {
            level_=unsigned((best+ceiling)/2);
            hz_=target;
            return;
        }
        if (best>=0) {
            level_=unsigned(best);
            hz_=target;
            finished_=true;
            return;
        }
    }
    double fastest=std::numeric_limits<double>::infinity();
    for (unsigned i=0;i<calibrationLevels.size();++i) {
        // Under the fallback budget, favor the lower-cost setup when medians are effectively tied.
        if (trials_[i] && trials_[i]->median<fastest*.96) {
            fastest=trials_[i]->median;
            level_=i;
        }
    }
    hz_=30;
    finished_=true;
}

void BenchmarkSamples::csvHeader(std::ostream& out) {
    out<<"pass,frame,fps,render_ms,render_width,render_height"<<usageColumns<<'\n';
}
void BenchmarkSamples::csvFrame(std::ostream& out,std::string_view pass,unsigned frame,double seconds,
    const gfx::Statistics& stats,const BenchmarkUsage& usage) {
    out<<pass<<','<<frame<<','<<(seconds>0.?1./seconds:0.)<<','<<seconds*1000.<<','
        <<stats.renderWidth<<','<<stats.renderHeight;
    csvUsage(out,usage);
    out<<'\n';
}

void BenchmarkSamples::profileCsvHeader(std::ostream& out) {
    out<<"scene,frame,wall_ms,gpu_ms_delayed,prepare_ms,geometry_ms,shadow_ms,base_lighting_ms,ssr_ms,ssgi_ms,"
          "probe_ms,post_ms,draws,triangles,tile_light_entries,mesh_upload_bytes,mip_upload_bytes,"
          "render_width,render_height,gpu_budget_level,world_reflection_rays,"
          "virtual_pages,virtual_page_requests,virtual_page_uploads,virtual_cache_bytes,"
          "instance_uploads,instance_buffer_allocations,instance_upload_bytes,"
          "sun_cascades,local_shadow_maps,local_shadow_updates,cluster_depth_slices,max_cluster_lights,"
          "camera_meshes,culled_meshes,culled_sprites\n";
}
void BenchmarkSamples::profileCsvFrame(std::ostream& out,std::string_view scene,unsigned frame,double seconds,const gfx::Statistics& s) {
    out<<scene<<','<<frame<<','<<seconds*1000.<<','<<s.gpuMilliseconds<<','<<s.preparationMilliseconds<<','<<
        s.geometryMilliseconds<<','<<s.shadowMilliseconds<<','<<s.baseLightingMilliseconds<<','<<s.reflectionMilliseconds<<','<<
        s.indirectMilliseconds<<','<<s.probeMilliseconds<<','<<s.postMilliseconds<<','<<s.drawCalls<<','<<s.triangles<<','<<
        s.lightTileReferences<<','<<s.meshUploadBytes<<','<<s.mipUploadBytes<<','<<s.renderWidth<<','<<s.renderHeight<<','<<
        s.gpuBudgetLevel<<','<<s.worldReflectionTracing<<','<<s.virtualPages<<','<<s.virtualPageRequests<<','<<
        s.virtualPageUploads<<','<<s.virtualTextureBytes<<','<<s.instanceUploads<<','<<
        s.instanceBufferAllocations<<','<<s.instanceUploadBytes<<','<<s.shadowCascades<<','<<
        s.localShadowMaps<<','<<s.localShadowUpdates<<','<<s.lightClusterDepthSlices<<','<<s.maxLightsPerCluster<<','<<
        s.sceneDraws<<','<<s.culledDraws<<','<<s.culledSprites<<'\n';
}

void BenchmarkSamples::summaryHeader(std::ostream& out) {
    out<<"frames,mean_fps,mean_render_ms,median_render_ms,p95_render_ms,render_width,render_height";
}
BenchmarkReadout BenchmarkSamples::readout() const {
    if (empty()) return {};
    const auto [median,p95]=medianAndP95();
    const auto n=double(count());
    return {count(),totalMs_>0.?n/seconds():0.,totalMs_/n,median,p95,width_,height_,usage_};
}
void BenchmarkSamples::csvSummary(std::ostream& out) const {
    const auto s=readout();
    out<<s.frames<<','<<s.fps<<','<<s.meanMs<<','<<s.medianMs<<','<<s.p95Ms<<','<<s.width<<','<<s.height;
}

BenchmarkReport::BenchmarkReport(const std::filesystem::path& directory,std::string_view version,const rf::GraphicsDriver& driver,
    DisplaySize size,PerformanceTier tier):directory_(std::filesystem::absolute(directory)),
    sampling_(tier==PerformanceTier::Software?softwareBenchmarkSampling:hardwareBenchmarkSampling) {
    reserveReport(directory_);
    run_.open(directory_/"run.txt");
    summary_.open(directory_/"summary.csv");
    frames_.open(directory_/"frames.csv");
    for (auto* stream:{&run_,&summary_,&frames_}) {
        stream->imbue(std::locale::classic());
        *stream<<std::setprecision(9);
    }
    check();
    run_<<"Apex Relay "<<version<<" / JSD "<<gfx::Version<<'\n'
        <<"Renderer "<<driver.renderer<<'\n'<<"Driver "<<driver.vendor<<" / "<<driver.version<<'\n'
        <<"Graphics path "<<rf::graphicsPathName(driver.path)<<'\n'
        <<"Display "<<size.width<<"x"<<size.height<<'\n'
        <<"Route Foundry Bridge at 90 km/h with one fixed chase camera sequence\n"
        <<"Passes "<<benchmarkSuitePasses<<" / warmup frames "<<sampling_.warmup
        <<" / measured frames "<<sampling_.frames<<'\n'
        <<"Render time covers drawing and GPU completion.\n"
        <<"CPU and RAM refer to the system. GPU and dedicated VRAM refer to the active adapter.\n"
        <<"Summary usage is time-weighted. Used memory is the sampled peak. Blank counters are unavailable.\n";
    summary_<<"pass,preset,lighting,surface,";
    BenchmarkSamples::summaryHeader(summary_);
    summary_<<",output_width,output_height"<<usageColumns<<",screenshot\n";
    BenchmarkSamples::csvHeader(frames_);
    run_.flush();
    check();
}
void BenchmarkReport::sample(double seconds,const gfx::Statistics& stats,const BenchmarkUsage& usage) {
    samples_.add(seconds,stats,usage);
    BenchmarkSamples::csvFrame(frames_,benchmarkPass(completed_).fileStem(),unsigned(samples_.count()),seconds,stats,usage);
}
void BenchmarkReport::savePass(gfx::FramePixels pixels) {
    const auto pass=benchmarkPass(completed_);
    const auto stem=pass.fileStem(),screenshot=stem+".png";
    for (std::size_t i=3;i<pixels.rgba.size();i+=4) pixels.rgba[i]=255;
    jsd::project::writePng({pixels.width,pixels.height,4,std::move(pixels.rgba)},directory_/screenshot);
    summary_<<stem<<','<<presetFile(pass.preset)<<','<<(pass.night?"night":"day")<<','
        <<surfaceFiles[unsigned(pass.surface)]<<',';
    samples_.csvSummary(summary_);
    summary_<<','<<pixels.width<<','<<pixels.height;
    csvUsage(summary_,samples_.readout().usage);
    summary_<<','<<screenshot<<'\n';
    summary_.flush();
    frames_.flush();
    check();
    ++completed_;
    samples_={};
}
void BenchmarkReport::close(std::string_view outcome) {
    run_<<"Outcome "<<outcome<<" / "<<completed_<<" completed passes\n";
    run_.close();
    summary_.close();
    frames_.close();
    check();
}
void BenchmarkReport::check() const {
    if (!run_ || !summary_ || !frames_) throw std::runtime_error("Could not write the benchmark reports");
}

std::string BenchmarkSamples::residency() const {
    char row[384];
    const auto mib=[](std::size_t bytes) { return double(bytes)/(1024.*1024.); };
    std::snprintf(row,sizeof(row),
        "Streaming peaks  %u meshes / %u queued / %.1f MiB detailed geometry / %.2f MiB compressed textures / %.2f MiB mesh + %.2f MiB mip uploads per frame"
        " / %u virtual pages in %.1f MiB / %u page uploads per frame",
        meshCount_,pendingMeshes_,mib(meshBytes_),mib(compressedBytes_),mib(meshUpload_),mib(mipUpload_),
        virtualPages_,mib(virtualBytes_),virtualUploads_);
    return row;
}
}
