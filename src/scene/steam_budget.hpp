#pragma once

#include <frontier/renderer.hpp>
#include <algorithm>
#include <cmath>

namespace relay::scene_detail {

// Only consume previous frame statistics. Do not start a GPU query, read back
// a texture, or wait for the queue on behalf of this optional effect.
class SteamBudget {
    float quiet_{},strength_{};
public:
    void reset() { quiet_=strength_=0.f; }

    float sample(const rf::gfx::Statistics& frame,float dt,int targetHz) {
        const double targetMs=1000./double(targetHz>0?targetHz:30);
        const bool measured=frame.gpuTimingFrameId && frame.gpuTimingFrameId<=frame.frameId &&
            frame.frameId-frame.gpuTimingFrameId<=8 && frame.gpuMilliseconds>0. &&
            std::isfinite(frame.gpuMilliseconds);
        // When GPU timing is off, elapsed frame time includes present stalls.
        // Assume no spare capacity until there is sustained positive evidence.
        const double cost=std::max(frame.cpuMilliseconds,measured?frame.gpuMilliseconds:1000.*dt);
        if (!frame.frameId || !std::isfinite(dt) || dt<0.f || dt>.085f ||
            !std::isfinite(cost) || frame.gpuBudgetLevel || frame.lightTileOverflows ||
            frame.pendingVisibleTextures || frame.particleSprites>=1850u || cost>=targetMs*.95) {
            reset();
            return 0.f;
        }
        if (dt==0.f) return strength_;
        if (cost<=targetMs*.80 && cost>0.) {
            quiet_=std::min(.55f,quiet_+dt);
            if (quiet_>.42f) strength_=std::min(1.f,strength_+dt*2.7f);
        } else {
            quiet_=0.f;
            strength_=std::max(0.f,strength_-dt*4.f);
        }
        return strength_;
    }
};

} // namespace relay::scene_detail
