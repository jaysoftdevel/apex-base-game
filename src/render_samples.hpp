#pragma once
#include "scene.hpp"
#include <ostream>

namespace relay {
enum class ProfileSurface { Dry, Wet, Rain };

struct ProfileScene {
    GraphicsPreset preset;
    bool night;
    ProfileSurface surface;
    std::string fileStem() const;
    WeatherFrame weather(double seconds) const;
};

class RenderSamples {
public:
    void add(double seconds,const gfx::Statistics&);
    std::vector<std::string> results() const;
    std::string residency() const;
    static void profileCsvHeader(std::ostream&);
    static void profileCsvFrame(std::ostream&,std::string_view scene,unsigned frame,double seconds,const gfx::Statistics&);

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
};
}
