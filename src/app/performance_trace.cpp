#include "performance_trace.hpp"
#include <deque>
#include "benchmark_telemetry.hpp"

#include <frontier/platform.hpp>
#include <frontier/renderer.hpp>
#include <jsd/filesystem.hpp>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <map>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#include <time.h>
#endif

namespace relay::app {
namespace {
using Clock=std::chrono::steady_clock;
using Milliseconds=std::chrono::duration<double,std::milli>;
constexpr double mib=1024.*1024.;
constexpr double slowFrameMs=50.;
constexpr std::size_t historyLimit=24000;

#ifdef _WIN32
std::uint64_t ticks(FILETIME value) noexcept {
    return (std::uint64_t(value.dwHighDateTime)<<32u)|value.dwLowDateTime;
}
#endif

std::optional<double> threadMilliseconds() noexcept {
#ifdef _WIN32
    FILETIME creation{},exit{},kernel{},user{};
    if (GetThreadTimes(GetCurrentThread(),&creation,&exit,&kernel,&user))
        return double(ticks(kernel)+ticks(user))*.0001;
#else
    timespec cpu{};
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID,&cpu)==0)
        return double(cpu.tv_sec)*1000.+double(cpu.tv_nsec)*.000001;
#endif
    return {};
}

struct ProcessSample {
    std::optional<double> workingSetMiB,readMiB,onDiskReadMiB,faults,diskReadMs;
    std::optional<double> peakRssMiB,privateCommitMiB,anonymousRssMiB,swapMiB;
};

struct ProcessCounters {
#ifdef _WIN32
    PDH_HQUERY query{};
    PDH_HCOUNTER latency{};
    ProcessCounters() {
        const auto drive=rf::executableDirectory().root_name().wstring();
        if (drive.size()!=2 || drive.back()!=L':') return;
        if (PdhOpenQueryW(nullptr,0,&query)!=ERROR_SUCCESS) return;
        const auto counter=L"\\LogicalDisk("+drive+L")\\Avg. Disk sec/Read";
        if (PdhAddEnglishCounterW(query,counter.c_str(),0,&latency)==ERROR_SUCCESS)
            PdhCollectQueryData(query);
    }
    ~ProcessCounters() { if (query) PdhCloseQuery(query); }
#else
    std::optional<double> physicalBytes,readBytes,majorFaults;
#endif
    std::optional<double> previousRead,previousFaults;

    ProcessSample sample() {
        ProcessSample value;
        std::optional<double> read,faults;
#ifdef _WIN32
        IO_COUNTERS io{};
        if (GetProcessIoCounters(GetCurrentProcess(),&io)) read=double(io.ReadTransferCount);
        PROCESS_MEMORY_COUNTERS_EX memory{};
        memory.cb=static_cast<DWORD>(sizeof(memory));
        if (K32GetProcessMemoryInfo(GetCurrentProcess(),
                reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),memory.cb)) {
            value.peakRssMiB=double(memory.PeakWorkingSetSize)/mib;
            value.privateCommitMiB=double(memory.PrivateUsage)/mib;
            value.workingSetMiB=double(memory.WorkingSetSize)/mib;
            faults=double(memory.PageFaultCount);
        }
        PDH_FMT_COUNTERVALUE result{};
        if (latency && PdhCollectQueryData(query)==ERROR_SUCCESS &&
            PdhGetFormattedCounterValue(latency,PDH_FMT_DOUBLE,nullptr,&result)==ERROR_SUCCESS &&
            (result.CStatus==PDH_CSTATUS_VALID_DATA || result.CStatus==PDH_CSTATUS_NEW_DATA) && result.doubleValue>=0.)
            value.diskReadMs=result.doubleValue*1000.;
#else
        std::ifstream status("/proc/self/status");
        for (std::string line;std::getline(status,line);) {
            unsigned long long kb=0;
            if (std::sscanf(line.c_str(),"VmRSS: %llu",&kb)==1) value.workingSetMiB=double(kb)/1024.;
            else if (std::sscanf(line.c_str(),"VmHWM: %llu",&kb)==1) value.peakRssMiB=double(kb)/1024.;
            else if (std::sscanf(line.c_str(),"RssAnon: %llu",&kb)==1) value.anonymousRssMiB=double(kb)/1024.;
            else if (std::sscanf(line.c_str(),"VmSwap: %llu",&kb)==1) value.swapMiB=double(kb)/1024.;
        }
        std::optional<double> physical;
        std::ifstream io("/proc/self/io");
        for (std::string field;io>>field;) {
            std::uint64_t bytes{};
            if (!(io>>bytes)) break;
            if (field=="rchar:") read=double(bytes);
            else if (field=="read_bytes:") physical=double(bytes);
        }
        if (physical && physicalBytes && *physical>=*physicalBytes)
            value.onDiskReadMiB=(*physical-*physicalBytes)/mib;
        physicalBytes=physical;
        rusage usage{};
        if (getrusage(RUSAGE_SELF,&usage)==0) faults=double(usage.ru_majflt);
#endif
        if (read && previousRead && *read>=*previousRead) value.readMiB=(*read-*previousRead)/mib;
        if (faults && previousFaults && *faults>=*previousFaults) value.faults=*faults-*previousFaults;
        previousRead=read;
        previousFaults=faults;
        return value;
    }
};

struct HardwareSample {
    double atMs{};
    BenchmarkUsage system;
    ProcessSample process;
};

struct GpuSample {
    double total,upload,geometry,shadow,fog,reflection,transparency,post,particles,base,indirect,probe;
};

struct FrameRow {
    double atMs{},intervalMs{},queueWaitMs{},rendererMs{},prepareMs{},meshCpuMs{};
    FramePhases phases;
    HardwareSample hardware;
    std::optional<GpuSample> gpu;
    std::uint64_t frame{},gpuUsageBytes{},gpuBudgetBytes{},dxrBytes{};
    unsigned width{},height{},outputWidth{},outputHeight{},draws{},triangles{},pendingMeshes{},particles{},lights{};
    std::size_t meshBytes{},mipBytes{};
    std::size_t residentMeshBytes{},residentTextureBytes{};
    double uploadCpuMs{},uploadFenceMs{},lightsCpuMs{},instancesCpuMs{};
    unsigned localLights{},lightReferences{},shadowUpdates{};
    unsigned sceneDraws{},culledDraws{},indirectDraws{},gpuDrivenInstances{},lightClusters{};
    unsigned preparationWorkers{},indirectCommands{},workerCommandLists{},commandRecordingLanes{};
    unsigned graphPasses{},graphTransitions{},graphAliases{},asyncComputeDispatches{},asyncParticleSprites{},asyncShadowTiles{};
    std::uint64_t graphReusedBytes{};
    bool opaqueDepthPrepass{},asyncOcclusion{},asyncShadowedFog{};
    std::string scenario;
    float speed{};
    unsigned dxrInstances{};
    bool vsync{},dxrReflections{},dxrShadows{},dlssActive{},fsr2Active{},waveDepth{};
};

double frameTime(const FrameRow& row) {
    return row.intervalMs>0.?row.intervalMs:row.phases.frameMs;
}

std::string_view signal(const FrameRow& row,bool software) {
    const auto wall=frameTime(row);
    if (wall<slowFrameMs) return "normal";
    const auto& phases=row.phases;
    const auto& hardware=row.hardware;
    if (phases.assets.milliseconds>=wall*.25) return "asset reads on main thread";
    const bool ramPressure=hardware.system.ramTotalMiB && hardware.system.ramUsedMiB &&
        *hardware.system.ramTotalMiB-*hardware.system.ramUsedMiB<512. && hardware.process.faults.value_or(0)>0.;
    const bool vramPressure=row.gpuBudgetBytes && row.gpuUsageBytes>=row.gpuBudgetBytes;
    if (ramPressure || vramPressure) return "memory pressure signal";
    if (row.lightsCpuMs>=wall*.25) return "light clustering or GL buffer update";
    if (row.instancesCpuMs>=wall*.25) return "instance packing or GL buffer update";
    if (row.gpu && row.gpu->total>=wall*.68) return software?"software renderer work":"GPU work";
    if (row.uploadFenceMs>=wall*.25) return "upload fence wait";
    if (row.queueWaitMs>=wall*.42) return "GPU queue wait";
    if (row.meshCpuMs>=wall*.25) return "mesh streaming CPU work";
    if (phases.mainCpuMs && *phases.mainCpuMs>=wall*.58) return "main-thread CPU work";
    if (phases.presentMs>=wall*.42) return "Present wait";
    if (phases.cityMs>=wall*.25) return "city streaming";
    return "unattributed";
}

void field(std::ostream& out,const std::optional<double>& value) {
    out<<',';
    if (value) out<<*value;
}

std::filesystem::path sessionDirectory(const std::filesystem::path& output) {
    std::filesystem::create_directories(output);
    const auto now=std::chrono::system_clock::now();
    const auto seconds=std::chrono::floor<std::chrono::seconds>(now);
    const auto clock=std::chrono::system_clock::to_time_t(seconds);
    std::tm local{};
#ifdef _WIN32
    if (localtime_s(&local,&clock)!=0)
#else
    if (!localtime_r(&clock,&local))
#endif
        throw std::runtime_error("Cannot determine the local trace start time");
    std::ostringstream label;
    label.imbue(std::locale::classic());
    label<<std::put_time(&local,"ApexRelay-FPS-%Y-%m-%d_%H-%M-%S-")
         <<std::setfill('0')<<std::setw(3)<<std::chrono::duration_cast<std::chrono::milliseconds>(now-seconds).count()
         <<"-v" APEX_RELAY_VERSION;
    const auto base=label.str();
    for (unsigned index=0;;++index) {
        const auto name=index?base+"-"+std::to_string(index):base;
        auto directory=output/name;
        if (std::filesystem::create_directory(directory)) return directory;
    }
}
}

std::optional<double> currentThreadMilliseconds() noexcept {
    return threadMilliseconds();
}

std::optional<double> processMilliseconds() noexcept {
#ifdef _WIN32
    FILETIME creation{},exit{},kernel{},user{};
    if (GetProcessTimes(GetCurrentProcess(),&creation,&exit,&kernel,&user))
        return double(ticks(kernel)+ticks(user))*.0001;
#else
    timespec cpu{};
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&cpu)==0)
        return double(cpu.tv_sec)*1000.+double(cpu.tv_nsec)*.000001;
#endif
    return {};
}

FrameMeasurement::FrameMeasurement(FramePhases& phases) noexcept
    :phases_(phases),started_(threadMilliseconds()),previous_(jsd::setAssetReadStatistics(&phases.assets)) {}
FrameMeasurement::~FrameMeasurement() {
    jsd::setAssetReadStatistics(previous_);
}
void FrameMeasurement::finish() noexcept {
    if (const auto stopped=threadMilliseconds();started_ && stopped && *stopped>=*started_)
        phases_.mainCpuMs=*stopped-*started_;
}

struct PerformanceTrace::State {
    State(const rf::Platform& platform,const std::filesystem::path& output,bool fullDrive)
        :directory(sessionDirectory(output)),driver(platform.graphicsDriver()),telemetry(platform) {
        // Keep every presented frame of long benchmarks. Live gameplay retains its ring.
        keepAll=fullDrive;
        worker=std::jthread([this](std::stop_token stop) {
            try {
                ProcessCounters process;
                // Keep low-rate samples even if the driver or OS terminates the
                // game before shutdown. Never hold the game lock during file I/O.
                std::ofstream trend(directory/"memory.csv");
                trend.imbue(std::locale::classic());
                trend<<std::fixed<<std::setprecision(2)
                    <<"time_ms,process_rss_mib,process_peak_rss_mib,process_private_commit_mib,"
                      "process_anonymous_rss_mib,process_swap_mib,ram_used_mib,ram_total_mib,"
                      "vram_used_mib,vram_total_mib\n";
                while (!stop.stop_requested()) {
                    HardwareSample sample{Milliseconds(Clock::now()-started).count(),telemetry.sample(),process.sample()};
                    if (trend) {
                        trend<<sample.atMs;
                        field(trend,sample.process.workingSetMiB);
                        field(trend,sample.process.peakRssMiB);
                        field(trend,sample.process.privateCommitMiB);
                        field(trend,sample.process.anonymousRssMiB);
                        field(trend,sample.process.swapMiB);
                        field(trend,sample.system.ramUsedMiB);
                        field(trend,sample.system.ramTotalMiB);
                        field(trend,sample.system.vramUsedMiB);
                        field(trend,sample.system.vramTotalMiB);
                        trend<<'\n'<<std::flush;
                        if (trend) ++trendSamples;
                    }
                    std::unique_lock lock(mutex);
                    hardware=std::move(sample);
                    ready.wait_for(lock,stop,std::chrono::milliseconds(500),[]{return false;});
                }
                trend.close();
                trendComplete=bool(trend) && trendSamples>0;
            } catch (const std::exception& error) {
                std::clog<<"Apex Relay hardware sampling stopped: "<<error.what()<<'\n';
            }
        });
    }

    void save() {
        if (saveAttempted) return;
        saveAttempted=true;
        worker.request_stop();
        worker.join();
        std::ofstream frames(directory/"frames.csv"),summary(directory/"summary.txt");
        frames.exceptions(std::ios::badbit|std::ios::failbit);
        summary.exceptions(std::ios::badbit|std::ios::failbit);
        frames.imbue(std::locale::classic());
        summary.imbue(std::locale::classic());
        frames<<std::fixed<<std::setprecision(3)
            <<"time_ms,frame_id,frame_interval_ms,game_work_ms,main_cpu_ms,simulation_ms,render_and_present_ms,"
              "present_wait_ms,city_build_ms,queue_wait_ms,gpu_ms,gpu_upload_ms,gpu_geometry_ms,gpu_shadow_ms,"
              "gpu_fog_ms,gpu_reflection_ms,gpu_transparency_ms,gpu_post_ms,asset_read_ms,asset_read_bytes,asset_reads,"
              "process_rss_mib,ram_used_mib,ram_total_mib,vram_used_mib,vram_total_mib,vram_local_used_mib,"
              "vram_local_budget_mib,system_cpu_percent,adapter_gpu_percent,metrics_age_ms,process_read_mib_per_sample,"
              "physical_read_mib_per_sample,page_faults_per_sample,volume_avg_disk_read_ms,width,height,draws,triangles,"
              "mesh_upload_bytes,mip_upload_bytes,pending_meshes,speed_kmh,vsync,game_scene_setup_ms,renderer_wall_ms,"
              "renderer_preparation_ms,mesh_stream_cpu_ms,gpu_transparent_mesh_ms,gpu_particles_ms,output_width,output_height,"
              "particle_sprites,light_sprites,signal,scenario,resource_stream_cpu_ms,upload_fence_wait_ms,"
              "gpu_base_lighting_ms,gpu_indirect_ms,gpu_probe_ms,mesh_resident_mib,texture_resident_mib,"
              "local_lights,light_cluster_references,local_shadow_updates,scene_draws,culled_draws,indirect_draws,"
              "gpu_driven_instances,light_clusters,process_peak_rss_mib,process_private_commit_mib,"
              "process_anonymous_rss_mib,process_swap_mib,dxr_reflections,dxr_shadows,dlss_active,dxr_instances,dxr_bytes,wave_depth,fsr2_active,"
              "next_simulation_ms,simulation_overlap_ms,simulation_join_ms,preparation_workers,indirect_commands,"
              "worker_command_lists,command_recording_lanes,opaque_depth_prepass,graph_passes,graph_transitions,"
              "graph_aliases,graph_reused_bytes,async_compute_dispatches,async_particle_sprites,async_occlusion,async_shadowed_fog,"
              "async_shadow_tiles,gl_light_grid_cpu_ms,gl_instance_stream_cpu_ms\n";
        const bool dx11=driver.path==rf::GraphicsPath::Direct3D11;
        const bool dx12=driver.path==rf::GraphicsPath::Direct3D12;
        std::vector<double> times;
        times.reserve(rows.size());
        std::optional<double> firstRss,lastRss,peakRss;
        std::uint64_t dxrPeakBytes{},localPeakBytes{};
        unsigned peakInstances{},reflectionFrames{},shadowFrames{},dlssFrames{},fsr2Frames{};
        std::map<std::string,std::vector<double>> scenarios;
        for (std::size_t i=0;i<rows.size();++i) {
            const auto& row=rows[(!keepAll && rows.size()==historyLimit?(cursor+i)%rows.size():i)];
            const auto& p=row.phases;
            frames<<row.atMs<<','<<row.frame<<','<<std::setprecision(9)<<frameTime(row)
                <<','<<std::setprecision(3)<<p.frameMs;
            field(frames,p.mainCpuMs);
            frames<<','<<p.simulationMs<<','<<p.renderMs<<','<<p.presentMs<<','<<p.cityMs;
            field(frames,dx12?std::optional(row.queueWaitMs):std::nullopt);
            if (row.gpu) {
                frames<<','<<row.gpu->total<<','<<row.gpu->upload<<','<<row.gpu->geometry<<','<<row.gpu->shadow;
                field(frames,dx11?std::nullopt:std::optional(row.gpu->fog));
                field(frames,dx11?std::nullopt:std::optional(row.gpu->reflection));
                frames<<','<<row.gpu->transparency<<','<<row.gpu->post;
            } else frames<<",,,,,,,,";
            frames<<','<<p.assets.milliseconds<<','<<p.assets.bytes<<','<<p.assets.reads;
            if (const auto rss=row.hardware.process.workingSetMiB) {
                if (!firstRss) firstRss=rss;
                lastRss=rss;
                peakRss=std::max(peakRss.value_or(0.),*rss);
            }
            field(frames,row.hardware.process.workingSetMiB);
            field(frames,row.hardware.system.ramUsedMiB);
            field(frames,row.hardware.system.ramTotalMiB);
            field(frames,row.hardware.system.vramUsedMiB);
            field(frames,row.hardware.system.vramTotalMiB);
            field(frames,row.gpuBudgetBytes?std::optional(double(row.gpuUsageBytes)/mib):std::nullopt);
            field(frames,row.gpuBudgetBytes?std::optional(double(row.gpuBudgetBytes)/mib):std::nullopt);
            field(frames,row.hardware.system.cpuPercent);
            field(frames,row.hardware.system.gpuPercent);
            frames<<','<<std::max(0.,row.atMs-row.hardware.atMs);
            field(frames,row.hardware.process.readMiB);
            field(frames,row.hardware.process.onDiskReadMiB);
            field(frames,row.hardware.process.faults);
            field(frames,row.hardware.process.diskReadMs);
            frames<<','<<row.width<<','<<row.height<<','<<row.draws<<','<<row.triangles<<','<<row.meshBytes<<','
                <<row.mipBytes<<','<<row.pendingMeshes<<','<<row.speed*3.6f<<','<<row.vsync<<','
                <<p.sceneMs<<','<<row.rendererMs<<','<<row.prepareMs;
            field(frames,dx12?std::optional(row.meshCpuMs):std::nullopt);
            field(frames,dx12 && row.gpu?std::optional(std::max(0.,row.gpu->transparency-row.gpu->particles)):std::nullopt);
            field(frames,dx12 && row.gpu?std::optional(row.gpu->particles):std::nullopt);
            frames<<','<<row.outputWidth<<','<<row.outputHeight<<','<<row.particles<<','<<row.lights<<','<<signal(row,driver.isSoftware())
                <<','<<row.scenario<<','<<row.uploadCpuMs;
            field(frames,dx12?std::optional(row.uploadFenceMs):std::nullopt);
            field(frames,row.gpu && row.gpu->base>0.?std::optional(row.gpu->base):std::nullopt);
            field(frames,row.gpu && row.gpu->indirect>0.?std::optional(row.gpu->indirect):std::nullopt);
            field(frames,row.gpu && row.gpu->probe>0.?std::optional(row.gpu->probe):std::nullopt);
            frames<<','<<double(row.residentMeshBytes)/mib<<','<<double(row.residentTextureBytes)/mib<<','<<row.localLights
                <<','<<row.lightReferences<<','<<row.shadowUpdates<<','<<row.sceneDraws<<','<<row.culledDraws
                <<','<<row.indirectDraws<<','<<row.gpuDrivenInstances<<','<<row.lightClusters;
            field(frames,row.hardware.process.peakRssMiB);
            field(frames,row.hardware.process.privateCommitMiB);
            field(frames,row.hardware.process.anonymousRssMiB);
            field(frames,row.hardware.process.swapMiB);
            frames<<','<<row.dxrReflections<<','<<row.dxrShadows<<','<<row.dlssActive
                <<','<<row.dxrInstances<<','<<row.dxrBytes<<','<<row.waveDepth<<','<<row.fsr2Active
                <<','<<p.nextSimulationMs<<','<<p.simulationOverlapMs<<','<<p.simulationJoinMs
                <<','<<row.preparationWorkers<<','<<row.indirectCommands<<','<<row.workerCommandLists
                <<','<<row.commandRecordingLanes<<','<<row.opaqueDepthPrepass<<','<<row.graphPasses
                <<','<<row.graphTransitions<<','<<row.graphAliases<<','<<row.graphReusedBytes
                <<','<<row.asyncComputeDispatches<<','<<row.asyncParticleSprites
                <<','<<row.asyncOcclusion<<','<<row.asyncShadowedFog<<','<<row.asyncShadowTiles;
            field(frames,!dx11 && !dx12?std::optional(row.lightsCpuMs):std::nullopt);
            field(frames,!dx11 && !dx12?std::optional(row.instancesCpuMs):std::nullopt);
            frames<<'\n';
            reflectionFrames+=row.dxrReflections;
            shadowFrames+=row.dxrShadows;
            dlssFrames+=row.dlssActive;
            fsr2Frames+=row.fsr2Active;
            peakInstances=std::max(peakInstances,row.dxrInstances);
            dxrPeakBytes=std::max(dxrPeakBytes,row.dxrBytes);
            if (row.gpuBudgetBytes) localPeakBytes=std::max(localPeakBytes,row.gpuUsageBytes);
            times.push_back(frameTime(row));
            if (!row.scenario.empty()) scenarios[row.scenario].push_back(frameTime(row));
        }
        const auto distribution=[&](std::vector<double>& values) {
            std::ranges::sort(values);
            const auto percentile=[&](std::size_t percent) { return values[(values.size()*percent+99u)/100u-1u]; };
            const auto median=(values[(values.size()-1u)/2u]+values[values.size()/2u])*.5;
            summary<<std::fixed<<std::setprecision(2)<<values.size()<<" frames, median "<<median<<" ms, p95 "
                <<percentile(95)<<" ms, p99 "<<percentile(99)<<" ms, slowest "<<values.back()<<" ms.\n";
        };
        summary<<"Apex Relay "<<APEX_RELAY_VERSION<<" frame timing\n"<<driver.renderer<<'\n'<<driver.version<<'\n';
        summary<<rows.size()<<" recent driving frames. Blank fields are unavailable.\n";
        if (dx12 && !rows.empty()) {
            summary<<"Measured DXR reflection frames "<<reflectionFrames<<", DXR shadow frames "<<shadowFrames
                <<", DLSS frames "<<dlssFrames<<", FSR 2 frames "<<fsr2Frames<<".\n"
                <<"Peak DXR instances "<<peakInstances<<", peak DXR allocation "<<dxrPeakBytes<<" bytes.\n";
            summary<<"Each indirect draw call can submit several indirect commands. Recording lanes include the caller.\n";
            if (localPeakBytes)
                summary<<"Local graphics memory peak "<<std::fixed<<std::setprecision(1)<<double(localPeakBytes)/mib
                    <<" MiB. DXR allocation and local graphics memory totals can overlap.\n";
        }
        if (firstRss) summary<<std::fixed<<std::setprecision(1)
            <<"Process RAM in MiB across sampled driving frames, first "<<*firstRss
            <<", peak "<<*peakRss<<", last "<<*lastRss<<".\n";
        if (const auto peak=hardware.process.peakRssMiB)
            summary<<"OS process peak resident memory through the last sample, including loading, "
                   <<std::fixed<<std::setprecision(1)<<*peak<<" MiB.\n";
        summary<<"Memory samples written to memory.csv, "<<trendSamples<<". ";
        if (!trendComplete) summary<<"The memory log is missing or incomplete. ";
        summary<<"The GPU mesh column in frames.csv counts streamed mesh payloads only.\n";
        if (!times.empty()) {
            distribution(times);
            const auto slow=std::ranges::max_element(rows,{},frameTime);
            summary<<"Slowest frame signal: "<<signal(*slow,driver.isSoftware())<<". See frames.csv for overlapping signals and timings.\n";
        }
        for (auto& [scenario,values]:scenarios) {
            summary<<scenario<<" | ";
            distribution(values);
        }
#ifdef _WIN32
        summary<<"Process read counts may include cache and other I/O. Page-fault counts include soft faults.\n"
               <<"Volume latency is sampled for the installation drive when Windows exposes the counter.\n";
#else
        summary<<"Physical read bytes and major faults are sampled at process level.\n";
#endif
        summary<<"Asset read time includes synchronous file access through the filesystem cache. GPU timing is matched to its frame.\n"
               <<"Renderer phases are included in render-and-present wall time. GPU work can overlap CPU work.\n"
               <<"Simulation time covers the current frame on the main thread. Next simulation time measures the driving worker.\n"
               <<"Simulation overlap measures the part concurrent with CPU render submission. Join time measures the wait after submission.\n";
        frames.flush();
        summary.flush();
        std::clog<<"Apex Relay frame timing saved to "<<jsd::path_utf8(directory)<<'\n';
    }

    const std::filesystem::path directory;
    const rf::GraphicsDriver driver;
    const Clock::time_point started=Clock::now();
    BenchmarkTelemetry telemetry;
    std::mutex mutex;
    std::condition_variable_any ready;
    HardwareSample hardware;
    bool keepAll{};
    std::deque<FrameRow> rows;
    std::size_t cursor{},last{};
    // Written by the sampler and inspected only after joining that thread.
    std::size_t trendSamples{};
    bool trendComplete{};
    std::uint64_t gpuMatched{};
    bool waitingForInterval=false,saveAttempted=false;
    std::jthread worker;
};

PerformanceTrace::PerformanceTrace(const rf::Platform& platform,const std::filesystem::path& output,bool fullDrive)
    :state_(std::make_unique<State>(platform,output,fullDrive)) {}
PerformanceTrace::~PerformanceTrace() {
    try { finish(); }
    catch (const std::exception& error) { std::cerr<<"Apex Relay frame timing could not be saved: "<<error.what()<<'\n'; }
}

void PerformanceTrace::finish() { state_->save(); }

void PerformanceTrace::observeInterval(double seconds) noexcept {
    auto& s=*state_;
    if (!s.waitingForInterval) return;
    s.rows[s.last].intervalMs=seconds*1000.;
    s.waitingForInterval=false;
}

const std::filesystem::path& PerformanceTrace::directory() const { return state_->directory; }

void PerformanceTrace::record(const FramePhases& phases,const rf::gfx::Statistics& graphics,float speed,bool vsync,
                              std::string_view scenario) {
    auto& s=*state_;
    FrameRow row;
    row.atMs=Milliseconds(Clock::now()-s.started).count();
    row.phases=phases;
    row.frame=graphics.frameId;
    row.queueWaitMs=graphics.gpuQueueWaitMilliseconds;
    row.rendererMs=graphics.cpuMilliseconds;
    row.prepareMs=graphics.preparationMilliseconds;
    row.meshCpuMs=graphics.meshStreamingCpuMilliseconds;
    row.uploadCpuMs=graphics.resourceStreamingCpuMilliseconds;
    row.lightsCpuMs=graphics.lightGridCpuMilliseconds;
    row.instancesCpuMs=graphics.instanceStreamCpuMilliseconds;
    row.uploadFenceMs=graphics.uploadFenceWaitMilliseconds;
    row.gpuUsageBytes=graphics.gpuMemoryUsageBytes;
    row.gpuBudgetBytes=graphics.gpuMemoryBudgetBytes;
    row.dxrBytes=graphics.dxrBytes;
    row.dxrInstances=graphics.dxrInstances;
    row.dxrReflections=graphics.dxrReflections;
    row.dxrShadows=graphics.dxrShadows;
    row.dlssActive=graphics.dlssActive;
    row.fsr2Active=graphics.fsr2Active;
    row.waveDepth=graphics.dxrReflections && graphics.screenReflectionPasses==3u;
    row.width=graphics.renderWidth;
    row.height=graphics.renderHeight;
    row.outputWidth=graphics.outputWidth;
    row.outputHeight=graphics.outputHeight;
    row.particles=graphics.particleSprites;
    row.lights=graphics.lightSprites;
    row.draws=graphics.drawCalls;
    row.triangles=graphics.triangles;
    row.pendingMeshes=graphics.pendingStreamedMeshes;
    row.meshBytes=graphics.meshUploadBytes;
    row.mipBytes=graphics.mipUploadBytes;
    row.residentMeshBytes=graphics.streamedMeshBytes;
    row.residentTextureBytes=graphics.textureBytes;
    row.localLights=graphics.localLights;
    row.lightReferences=graphics.lightTileReferences;
    row.shadowUpdates=graphics.localShadowUpdates;
    row.sceneDraws=graphics.sceneDraws;
    row.culledDraws=graphics.culledDraws;
    row.indirectDraws=graphics.indirectDraws;
    row.preparationWorkers=graphics.preparationWorkers;
    row.indirectCommands=graphics.indirectCommands;
    row.workerCommandLists=graphics.workerCommandLists;
    row.commandRecordingLanes=graphics.commandRecordingLanes;
    row.opaqueDepthPrepass=graphics.opaqueDepthPrepass;
    row.graphPasses=graphics.graphPasses;
    row.graphTransitions=graphics.graphTransitions;
    row.graphAliases=graphics.graphAliases;
    row.graphReusedBytes=graphics.graphReusedBytes;
    row.asyncComputeDispatches=graphics.asyncComputeDispatches;
    row.asyncParticleSprites=graphics.asyncParticleSprites;
    row.asyncOcclusion=graphics.asyncOcclusion;
    row.asyncShadowedFog=graphics.asyncShadowedFog;
    row.asyncShadowTiles=graphics.asyncShadowTiles;
    row.gpuDrivenInstances=graphics.gpuDrivenInstances;
    row.lightClusters=graphics.lightClusters;
    row.speed=speed;
    row.vsync=vsync;
    row.scenario=scenario;
    {
        const std::lock_guard lock(s.mutex);
        row.hardware=s.hardware;
    }
    if (s.keepAll || s.rows.size()<historyLimit) {
        s.last=s.rows.size();
        s.rows.push_back(std::move(row));
    } else {
        s.last=s.cursor;
        s.rows[s.cursor]=std::move(row);
        s.cursor=(s.cursor+1u)%historyLimit;
    }
    s.waitingForInterval=true;
    collectGpu(graphics);
}

BenchmarkUsage PerformanceTrace::lastUsage() const {
    const auto& s=*state_;
    if (s.rows.empty()) return {};
    auto result=s.rows[s.last].hardware.system;
    if (s.driver.isSoftware()) {
        result.gpuPercent.reset();
        result.vramUsedMiB.reset();
        result.vramTotalMiB.reset();
    }
    return result;
}

void PerformanceTrace::collectGpu(const rf::gfx::Statistics& graphics) {
    auto& s=*state_;
    if (graphics.gpuTimingFrameId<=s.gpuMatched) return;
    s.gpuMatched=graphics.gpuTimingFrameId;
    for (std::size_t offset=0;offset<std::min<std::size_t>(s.rows.size(),240u);++offset) {
        auto& candidate=s.rows[(s.last+s.rows.size()-offset)%s.rows.size()];
        if (candidate.frame<s.gpuMatched) break;
        if (candidate.frame!=s.gpuMatched) continue;
        candidate.gpu=GpuSample{graphics.gpuMilliseconds,graphics.gpuUploadMilliseconds,graphics.geometryMilliseconds,
            graphics.shadowMilliseconds,graphics.volumetricMilliseconds,graphics.reflectionMilliseconds,
            graphics.transparentMilliseconds,graphics.postMilliseconds,graphics.particleMilliseconds,
            graphics.baseLightingMilliseconds,graphics.indirectMilliseconds,graphics.probeMilliseconds};
        break;
    }
}
}
