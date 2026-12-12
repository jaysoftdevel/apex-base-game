#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace relay::app {

// Resize only on sustained GPU pressure. A resize invalidates temporal history.
class TemporalScaleBudget {
public:
    void reset(float requested) noexcept {
        *this={};
        ceiling_=scale_=requested;
    }
    float observe(std::uint64_t current,std::uint64_t gpuFrame,double gpuMs) noexcept {
        if (!gpuFrame || gpuFrame<=lastFrame_ || gpuMs<=0. || !std::isfinite(gpuMs)) return scale_;
        lastFrame_=gpuFrame;
        const float floor=std::min(.70f,ceiling_);
        if (gpuMs>31. && scale_>floor) {
            fast_=0;
            if (++slow_>=24u) {
                scale_=std::max(floor,step(-1));
                lastFrame_=std::max(lastFrame_,current);
                slow_=0;
            }
            return scale_;
        }
        slow_=0;
        const float next=std::min(ceiling_,step(1));
        const double ratio=double(next)/double(scale_);
        if (next>scale_ && gpuMs*ratio*ratio<24.) {
            if (++fast_>=180u) {
                scale_=next;
                lastFrame_=std::max(lastFrame_,current);
                fast_=0;
            }
        } else fast_=0;
        return scale_;
    }
private:
    float step(int direction) const noexcept {
        return (std::round(scale_*20.f)+float(direction))/20.f;
    }
    float ceiling_=1.f,scale_=1.f;
    std::uint64_t lastFrame_{};
    unsigned slow_{},fast_{};
};

}
