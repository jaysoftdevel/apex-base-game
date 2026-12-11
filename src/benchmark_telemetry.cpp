#include "benchmark_telemetry.hpp"
#include <frontier/platform.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <cwchar>
#include <map>
#else
#include <dlfcn.h>
#endif

namespace relay {
namespace {
using Clock=std::chrono::steady_clock;
constexpr double bytesPerMiB=1048576.;
struct CpuTicks { std::uint64_t total, idle; };

#ifdef _WIN32
std::uint64_t ticks(FILETIME value) {
    return (std::uint64_t(value.dwHighDateTime)<<32u)|value.dwLowDateTime;
}

std::optional<CpuTicks> cpuTicks() {
    FILETIME idle{},kernel{},user{};
    if (!GetSystemTimes(&idle,&kernel,&user)) return {};
    return CpuTicks{ticks(kernel)+ticks(user),ticks(idle)};
}

void readRam(BenchmarkUsage& usage) {
    MEMORYSTATUSEX memory{};
    memory.dwLength=static_cast<DWORD>(sizeof(memory));
    if (!GlobalMemoryStatusEx(&memory)) return;
    usage.ramTotalMiB=double(memory.ullTotalPhys)/bytesPerMiB;
    usage.ramUsedMiB=double(memory.ullTotalPhys-memory.ullAvailPhys)/bytesPerMiB;
}

class GpuCounters {
public:
    explicit GpuCounters(const rf::Platform& platform) {
        const auto adapters=rf::Platform::graphicsAdapters(&platform);
        const auto active=std::find_if(adapters.begin(),adapters.end(),[](const auto& a) {
            return a.current && !a.software;
        });
        if (active==adapters.end()) return;
        dedicatedBytes_=active->dedicatedBytes;
        if (!active->nativeId || PdhOpenQueryW(nullptr,0,&query_)!=ERROR_SUCCESS) return;
        std::array<wchar_t,32> luid{};
        std::swprintf(luid.data(),luid.size(),L"luid_0x%08x_0x%08x",
            unsigned(active->nativeId>>32u),unsigned(active->nativeId&0xffffffffu));
        adapter_=luid.data();
        engines_=counter(L"\\GPU Engine(*)\\Utilization Percentage");
        if (dedicatedBytes_) memory_=counter(L"\\GPU Adapter Memory(*)\\Dedicated Usage");
        PdhCollectQueryData(query_);
    }

    ~GpuCounters() { if (query_) PdhCloseQuery(query_); }

    void read(BenchmarkUsage& usage) const {
        if (dedicatedBytes_) usage.vramTotalMiB=double(dedicatedBytes_)/bytesPerMiB;
        if (!query_ || PdhCollectQueryData(query_)!=ERROR_SUCCESS) return;
        // A single adapter may have multiple physical engines and several users of each engine.
        std::map<std::wstring_view,double> engines;
        const auto engineItems=items(engines_);
        for (const auto& item:engineItems.values()) {
            const auto part=adapterSuffix(item.szName);
            const auto type=part.find(L"_engtype_");
            if (type==std::wstring_view::npos || !valid(item)) continue;
            engines[part.substr(0,type)]+=item.FmtValue.doubleValue;
        }
        for (const auto& engine:engines)
            usage.gpuPercent=std::clamp(std::max(usage.gpuPercent.value_or(0.),engine.second),0.,100.);
        const auto memoryItems=items(memory_);
        for (const auto& item:memoryItems.values())
            if (!adapterSuffix(item.szName).empty() && valid(item))
                usage.vramUsedMiB=usage.vramUsedMiB.value_or(0.)+item.FmtValue.doubleValue/bytesPerMiB;
    }

private:
    struct CounterItems {
        std::vector<std::uint64_t> storage;
        DWORD count=0;
        std::span<const PDH_FMT_COUNTERVALUE_ITEM_W> values() const {
            return {reinterpret_cast<const PDH_FMT_COUNTERVALUE_ITEM_W*>(storage.data()),count};
        }
    };

    static CounterItems items(PDH_HCOUNTER counter) {
        if (!counter) return {};
        CounterItems result;
        DWORD size=0;
        if (PdhGetFormattedCounterArrayW(counter,PDH_FMT_DOUBLE,&size,&result.count,nullptr)!=PDH_MORE_DATA)
            return {};
        result.storage.resize((std::size_t(size)+7u)/8u);
        if (PdhGetFormattedCounterArrayW(counter,PDH_FMT_DOUBLE,&size,&result.count,
            reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(result.storage.data()))!=ERROR_SUCCESS)
            return {};
        return result;
    }

    PDH_HCOUNTER counter(const wchar_t* english) const {
        PDH_HCOUNTER localized=nullptr;
        if (PdhAddEnglishCounterW(query_,english,0,&localized)!=ERROR_SUCCESS) return nullptr;
        DWORD size=0;
        PDH_HCOUNTER values=nullptr;
        if (PdhGetCounterInfoW(localized,FALSE,&size,nullptr)==PDH_MORE_DATA) {
            std::vector<std::uint64_t> storage((std::size_t(size)+7u)/8u);
            auto* info=reinterpret_cast<PDH_COUNTER_INFO_W*>(storage.data());
            if (PdhGetCounterInfoW(localized,FALSE,&size,info)==ERROR_SUCCESS)
                PdhAddCounterW(query_,info->szFullPath,0,&values);
        }
        PdhRemoveCounter(localized);
        return values;
    }

    static bool valid(const PDH_FMT_COUNTERVALUE_ITEM_W& item) {
        return (item.FmtValue.CStatus==PDH_CSTATUS_VALID_DATA || item.FmtValue.CStatus==PDH_CSTATUS_NEW_DATA) &&
            item.FmtValue.doubleValue>=0.;
    }

    std::wstring_view adapterSuffix(const wchar_t* name) const {
        if (!name) return {};
        const std::wstring_view full(name);
        const auto position=full.find(L"luid_");
        if (position==std::wstring_view::npos || full.size()-position<=adapter_.size() ||
            _wcsnicmp(name+position,adapter_.c_str(),adapter_.size())!=0) return {};
        return full.substr(position+adapter_.size());
    }

    PDH_HQUERY query_=nullptr;
    PDH_HCOUNTER engines_=nullptr,memory_=nullptr;
    std::wstring adapter_;
    std::uint64_t dedicatedBytes_=0;
};
#else
std::optional<CpuTicks> cpuTicks() {
    std::ifstream input("/proc/stat");
    std::array<std::uint64_t,8> times{};
    std::string label;
    if (!(input>>label) || label!="cpu") return {};
    for (auto& time:times) if (!(input>>time)) return {};
    std::uint64_t total=0;
    for (const auto time:times) total+=time;
    return CpuTicks{total,times[3]+times[4]};
}

void readRam(BenchmarkUsage& usage) {
    std::ifstream input("/proc/meminfo");
    std::uint64_t total=0,available=0;
    for (std::string key;input>>key;) {
        if (key=="MemTotal:") input>>total;
        else if (key=="MemAvailable:") {
            if (input>>available && total && available<=total) {
                usage.ramTotalMiB=double(total)/1024.;
                usage.ramUsedMiB=double(total-available)/1024.;
            }
            return;
        }
        input.ignore(std::numeric_limits<std::streamsize>::max(),'\n');
    }
}

std::optional<double> metric(const std::filesystem::path& path) {
    std::ifstream input(path);
    double value=0.;
    if (input>>value && value>=0.) return value;
    return {};
}

class GpuCounters {
public:
    explicit GpuCounters(const rf::Platform& platform) {
        const auto driver=platform.graphicsDriver();
        if (driver.isSoftware()) return;
        const std::string name=driver.vendor+' '+driver.renderer;
        if (name.find("NVIDIA")!=std::string::npos) {
            openNvml(driver.renderer);
            return;
        }
        const char* vendor=nullptr;
        if (name.find("AMD")!=std::string::npos || name.find("Radeon")!=std::string::npos) vendor="0x1002";
        else if (name.find("Intel")!=std::string::npos) vendor="0x8086";
        if (!vendor) return;
        std::error_code error;
        const std::filesystem::directory_iterator end;
        for (std::filesystem::directory_iterator it("/sys/class/drm",error);!error && it!=end;it.increment(error)) {
            const auto card=it->path().filename().string();
            if (!card.starts_with("card") || card.size()<=4 || card.find_first_not_of("0123456789",4)!=std::string::npos)
                continue;
            const auto device=it->path()/"device";
            std::string pciVendor;
            if (!(std::ifstream(device/"vendor")>>pciVendor) || pciVendor!=vendor) continue;
            if (!device_.empty()) {
                device_.clear();
                return;
            }
            device_=device;
        }
    }

    ~GpuCounters() {
        if (initialized_) shutdown_();
        if (nvml_) dlclose(nvml_);
    }

    void read(BenchmarkUsage& usage) const {
        if (nvDevice_) {
            Utilization work{};
            if (utilization_ && utilization_(nvDevice_,&work)==0) usage.gpuPercent=double(work.gpu);
            Memory memory{};
            if (memory_ && memory_(nvDevice_,&memory)==0 && memory.total) {
                usage.vramUsedMiB=double(memory.used)/bytesPerMiB;
                usage.vramTotalMiB=double(memory.total)/bytesPerMiB;
            }
        } else if (!device_.empty()) {
            usage.gpuPercent=metric(device_/"gpu_busy_percent");
            if (const auto total=metric(device_/"mem_info_vram_total");total && *total>0.) {
                usage.vramTotalMiB=*total/bytesPerMiB;
                if (const auto used=metric(device_/"mem_info_vram_used")) usage.vramUsedMiB=*used/bytesPerMiB;
            }
        }
    }

private:
    // The driver installs NVML. Its documented C ABI does not require the CUDA SDK at build time.
    using NvDevice=void*;
    struct Utilization { unsigned gpu,memory; };
    struct Memory { unsigned long long total,free,used; };

    template<class Function> Function entry(const char* function) const {
        return reinterpret_cast<Function>(dlsym(nvml_,function));
    }

    void openNvml(const std::string& renderer) {
        nvml_=dlopen("libnvidia-ml.so.1",RTLD_LAZY|RTLD_LOCAL);
        if (!nvml_) return;
        const auto init=entry<int(*)()>("nvmlInit_v2");
        shutdown_=entry<int(*)()>("nvmlShutdown");
        if (!init || !shutdown_ || init()!=0) return;
        initialized_=true;
        const auto count=entry<int(*)(unsigned*)>("nvmlDeviceGetCount_v2");
        const auto handle=entry<int(*)(unsigned,NvDevice*)>("nvmlDeviceGetHandleByIndex_v2");
        const auto name=entry<int(*)(NvDevice,char*,unsigned)>("nvmlDeviceGetName");
        utilization_=entry<decltype(utilization_)>("nvmlDeviceGetUtilizationRates");
        memory_=entry<decltype(memory_)>("nvmlDeviceGetMemoryInfo");
        unsigned devices=0;
        if (!count || !handle || count(&devices)!=0) return;
        for (unsigned index=0;index<devices;++index) {
            NvDevice device=nullptr;
            if (handle(index,&device)!=0) continue;
            std::array<char,128> model{};
            if (devices>1 && (!name || name(device,model.data(),unsigned(model.size()))!=0 ||
                !model.front() || renderer.find(model.data())==std::string::npos)) continue;
            if (nvDevice_) {
                nvDevice_=nullptr;
                return;
            }
            nvDevice_=device;
        }
    }

    int (*shutdown_)()=nullptr;
    int (*utilization_)(NvDevice,Utilization*)=nullptr;
    int (*memory_)(NvDevice,Memory*)=nullptr;
    NvDevice nvDevice_=nullptr;
    void* nvml_=nullptr;
    bool initialized_=false;
    std::filesystem::path device_;
};
#endif
}

struct BenchmarkTelemetry::Source {
    explicit Source(const rf::Platform& platform):gpu(platform) {}
    GpuCounters gpu;
    std::optional<CpuTicks> previous;
    Clock::time_point sampled=Clock::time_point::min();
    BenchmarkUsage usage;
};

BenchmarkTelemetry::BenchmarkTelemetry(const rf::Platform& platform):source_(std::make_unique<Source>(platform)) {
    sample();
}
BenchmarkTelemetry::~BenchmarkTelemetry()=default;

BenchmarkUsage BenchmarkTelemetry::sample(bool lastFrame) {
    auto& source=*source_;
    const auto now=Clock::now();
    if (source.sampled!=Clock::time_point::min() &&
        now-source.sampled<(lastFrame?std::chrono::milliseconds(70):std::chrono::milliseconds(250)))
        return source.usage;
    BenchmarkUsage usage;
    if (const auto next=cpuTicks()) {
        if (source.previous && next->total>source.previous->total && next->idle>=source.previous->idle) {
            const auto total=next->total-source.previous->total;
            const auto idle=next->idle-source.previous->idle;
            usage.cpuPercent=100.*(1.-double(std::min(idle,total))/double(total));
        }
        source.previous=next;
    }
    readRam(usage);
    source.gpu.read(usage);
    source.sampled=now;
    source.usage=usage;
    return usage;
}
}
