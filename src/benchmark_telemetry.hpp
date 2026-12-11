#pragma once

#include <memory>
#include <optional>

namespace rf { class Platform; }

namespace relay {
struct BenchmarkUsage {
    std::optional<double> cpuPercent, gpuPercent;
    std::optional<double> ramUsedMiB, ramTotalMiB;
    std::optional<double> vramUsedMiB, vramTotalMiB;
};

class BenchmarkTelemetry {
public:
    explicit BenchmarkTelemetry(const rf::Platform&);
    ~BenchmarkTelemetry();
    BenchmarkUsage sample(bool lastFrame=false);

private:
    struct Source;
    std::unique_ptr<Source> source_;
};
}
