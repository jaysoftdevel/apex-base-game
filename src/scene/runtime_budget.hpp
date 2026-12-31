#pragma once

#include "../graphics.hpp"
#include <frontier/renderer.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace relay::scene_detail {

// Only optional scene work is elastic. No settings mutations, new timing
// queries or queue waits. The renderer owns its independent resolution policy.
class RuntimeBudget {
    GraphicsPreset preset_=GraphicsPreset::Custom;
    std::uint64_t lastFrame_{};
    float load_=1.f, busy_{}, spare_{}, pressure_{};
    bool armed_{};
public:
    bool minimal() const { return preset_==GraphicsPreset::Minimal; }
    bool performance() const { return preset_==GraphicsPreset::Performance; }
    bool active() const { return minimal() || performance(); }
    float pressure() const { return pressure_; }
    void reset() {
        lastFrame_=0;
        load_=1.f;
        busy_=spare_=pressure_=0.f;
        armed_=false;
    }
    void configure(GraphicsPreset preset) {
        if (preset_!=preset) reset();
        preset_=preset;
    }
    void sample(const gfx::Statistics& prior,float dt,bool driving) {
        if (!active()) return;
        // Hold detail on paused frames and through inspection passes. Never
        // count a loading, inspection or menu frame on returning to driving.
        if (!driving || !std::isfinite(dt) || dt<=0.f || dt>.25f || !prior.frameId) {
            armed_=false;
            busy_=spare_=0.f;
            return;
        }
        if (lastFrame_==prior.frameId) return;
        lastFrame_=prior.frameId;
        if (!armed_) { armed_=true; return; }
        const bool timed=prior.gpuTimingFrameId && prior.gpuTimingFrameId<=prior.frameId &&
            prior.frameId-prior.gpuTimingFrameId<=8 && std::isfinite(prior.gpuMilliseconds) &&
            prior.gpuMilliseconds>0.;
        const double cost=std::max(prior.cpuMilliseconds,timed?prior.gpuMilliseconds:1000.*dt);
        if (!std::isfinite(cost) || cost<=0.) return;
        // Preserve the preset's scene goal even when the benchmark disables
        // the renderer frame limiter. Bound the influence of a single stall.
        const float targetMs=1000.f/(minimal()?30.f:60.f);
        const float step=std::min(dt,.065f);
        const float ratio=std::min(1.8f,float(cost/targetMs));
        load_+=(ratio-load_)*(step/(.19f+step));
        busy_=load_>1.07f?std::min(1.f,busy_+step):0.f;
        spare_=load_<.88f?std::min(2.f,spare_+step):0.f;
        if (busy_>.24f) pressure_=std::min(1.f,pressure_+step*std::clamp(load_-1.f,.24f,.72f));
        else if (spare_>1.f) pressure_=std::max(0.f,pressure_-step*.21f);
    }
};
}
