#pragma once

#include "benchmark_telemetry.hpp"
#include "scene.hpp"
#include <filesystem>
#include <fstream>
#include <optional>
#include <string_view>

namespace relay {
enum class BenchmarkLight { Day, Night, Rain };
inline constexpr std::array benchmarkLights{BenchmarkLight::Day,BenchmarkLight::Night,BenchmarkLight::Rain};
inline constexpr std::array benchmarkNames{"Daylight","Night","Rain"};
enum class BenchmarkSurface { Dry, Wet, Rain };

struct BenchmarkPass {
    GraphicsPreset preset;
    bool night;
    BenchmarkSurface surface;
    std::string label() const;
    std::string fileStem() const;
    WeatherFrame weather(double seconds) const;
};
inline constexpr unsigned benchmarkSuitePasses=unsigned(graphicsPresets.size())*2u*3u;
struct BenchmarkSampling { unsigned warmup,frames; };
inline constexpr BenchmarkSampling hardwareBenchmarkSampling{12,48},softwareBenchmarkSampling{3,6};
BenchmarkPass benchmarkPass(unsigned index);

class CityBenchmark {
public:
    explicit CityBenchmark(const WorldArt&);
    void move(double seconds,BenchmarkLight);
    void move(double seconds,const WeatherFrame&);
    const Race& race() const { return race_; }

private:
    Race race_;
    float start_;
};

struct BenchmarkReadout {
    std::size_t frames{};
    double fps{},meanMs{},medianMs{},p95Ms{};
    unsigned width{},height{};
    BenchmarkUsage usage;
};

class BenchmarkSamples {
public:
    void add(double seconds,const gfx::Statistics&,const BenchmarkUsage& usage={});
    bool empty() const { return frameTimes_.empty(); }
    std::size_t count() const { return frameTimes_.size(); }
    double seconds() const { return totalMs_*.001; }
    std::array<double,2> medianAndP95() const;
    BenchmarkReadout readout() const;
    std::vector<std::string> results(bool compact=false) const;
    std::string residency() const;
    static void csvHeader(std::ostream&);
    static void csvFrame(std::ostream&,std::string_view pass,unsigned frame,double seconds,const gfx::Statistics&,
        const BenchmarkUsage&);
    static void profileCsvHeader(std::ostream&);
    static void profileCsvFrame(std::ostream&,std::string_view scene,unsigned frame,double seconds,const gfx::Statistics&);
    static void summaryHeader(std::ostream&);
    void csvSummary(std::ostream&) const;

private:
    std::vector<double> frameTimes_;
    double totalMs_{}, preparationMs_{}, gpuMs_{};
    std::array<double,7> lightingMs_{};
    std::array<unsigned,7> lightingSamples_{};
    std::uint64_t calls_{}, triangles_{}, instanceUploads_{}, instanceAllocations_{};
    unsigned gpuSamples_{}, textureBytes_{}, width_{}, height_{};
    unsigned probes_{}, meshCount_{}, pendingMeshes_{};
    std::size_t meshBytes_{}, compressedBytes_{}, meshUpload_{}, mipUpload_{};
    std::size_t virtualBytes_{};
    unsigned virtualPages_{}, virtualUploads_{};
    std::uint64_t tileReferences_{};
    unsigned maxBudgetLevel_{};
    bool rays_{};
    BenchmarkUsage usage_;
    double cpuWeight_{},gpuWeight_{};
};

class BenchmarkReport {
public:
    BenchmarkReport(const std::filesystem::path&,std::string_view version,const rf::GraphicsDriver&,
        DisplaySize,PerformanceTier);
    void sample(double seconds,const gfx::Statistics&,const BenchmarkUsage& usage={});
    void savePass(gfx::FramePixels pixels);
    void close(std::string_view outcome);
    unsigned completed() const { return completed_; }
    const std::filesystem::path& directory() const { return directory_; }
    BenchmarkSampling sampling() const { return sampling_; }
    BenchmarkReadout readout() const { return samples_.readout(); }

private:
    void check() const;
    std::filesystem::path directory_;
    std::ofstream run_,summary_,frames_;
    BenchmarkSamples samples_;
    BenchmarkSampling sampling_;
    unsigned completed_{};
};

struct BenchmarkLevel {
    GraphicsPreset preset;
    float scale{};
    GraphicsOptions options(PerformanceTier tier) const {
        auto value=graphics(preset,tier);
        if (scale>0.f) value.renderer.renderScale=scale;
        return value;
    }
};
inline constexpr std::array calibrationLevels{
    BenchmarkLevel{GraphicsPreset::Minimal,.50f}, BenchmarkLevel{GraphicsPreset::Minimal,.60f},
    BenchmarkLevel{GraphicsPreset::Performance,.55f}, BenchmarkLevel{GraphicsPreset::Performance},
    BenchmarkLevel{GraphicsPreset::High,.75f}, BenchmarkLevel{GraphicsPreset::High,.90f},
    BenchmarkLevel{GraphicsPreset::High}, BenchmarkLevel{GraphicsPreset::Max}
};
struct BenchmarkFrameTimes {
    double median{},p95{};
    bool fits(unsigned hz) const { return median<=940./hz && p95<=1080./hz; }
};
class BenchmarkSearch {
public:
    unsigned level() const { return level_; }
    unsigned targetHz() const { return hz_; }
    bool finished() const { return finished_; }
    const auto& trials() const { return trials_; }
    void measured(BenchmarkFrameTimes);

private:
    std::array<std::optional<BenchmarkFrameTimes>,calibrationLevels.size()> trials_{};
    unsigned level_=3,hz_=60;
    bool finished_{};
};
}
