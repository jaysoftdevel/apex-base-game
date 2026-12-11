#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace relay::app {

// Max can use four times the display's pixel count. Keep the requested settings
// and limit just the excess supersampling when the measured GPU workload persists.
class SupersampleGuard {
public:
    void reset(float requested) noexcept { *this={}; requested_=scale_=requested; }
    float observe(std::uint64_t current,std::uint64_t gpuFrame,double gpuMs) noexcept {
        if (requested_<=1.f || !gpuFrame || gpuFrame<=lastFrame_ || gpuMs<=0. || !std::isfinite(gpuMs)) return scale_;
        lastFrame_=gpuFrame;
        if (gpuMs>38. && scale_>1.f) {
            fast_=0;
            slowest_=std::max(slowest_,gpuMs);
            if (++slow_>=3u) {
                const float estimate=scale_*float(std::sqrt(28./slowest_));
                scale_=std::max(1.f,std::min(scale_-.25f,std::floor(estimate*4.f)*.25f));
                lastFrame_=std::max(lastFrame_,current);
                slow_=0;
                slowest_=0.;
            }
            return scale_;
        }
        slow_=0;
        slowest_=0.;
        const float next=std::min(requested_,scale_+.25f);
        const double ratio=double(next)/double(scale_);
        if (next>scale_ && gpuMs*ratio*ratio<27.) {
            if (++fast_>=150u) {
                scale_=next;
                lastFrame_=std::max(lastFrame_,current);
                fast_=0;
            }
        } else fast_=0;
        return scale_;
    }
private:
    float requested_=1.f,scale_=1.f;
    std::uint64_t lastFrame_{};
    double slowest_{};
    unsigned slow_{},fast_{};
};

}
