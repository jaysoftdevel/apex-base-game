#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>
#include <jsd/asset_package.hpp>

namespace rf { class Platform; }
namespace rf::gfx { struct Statistics; }

namespace relay::app {

struct FramePhases {
    double frameMs{},simulationMs{},renderMs{},presentMs{},cityMs{},sceneMs{};
    std::optional<double> mainCpuMs;
    jsd::AssetReadStatistics assets;
    double nextSimulationMs{},simulationOverlapMs{},simulationJoinMs{};
};

// Enabled only for a diagnostic run. Observes the calling thread, including waits inside asset reads.
class FrameMeasurement {
public:
    explicit FrameMeasurement(FramePhases&) noexcept;
    ~FrameMeasurement();
    FrameMeasurement(const FrameMeasurement&)=delete;
    FrameMeasurement& operator=(const FrameMeasurement&)=delete;
    void finish() noexcept;
private:
    FramePhases& phases_;
    std::optional<double> started_;
    jsd::AssetReadStatistics* previous_;
};

class PerformanceTrace {
public:
    PerformanceTrace(const rf::Platform&,const std::filesystem::path& output);
    ~PerformanceTrace();
    void observeInterval(double seconds) noexcept;
    void record(const FramePhases&,const rf::gfx::Statistics&,float speedMetresPerSecond,bool vsync,
        std::string_view scenario={});
    void collectGpu(const rf::gfx::Statistics&);
    void finish();
    const std::filesystem::path& directory() const;
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
