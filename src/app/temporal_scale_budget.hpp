#pragma once

#include "graphics.hpp"
#include <frontier/renderer.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace relay::app {

// Frame intervals include CPU, streaming and presentation costs, also on
// drivers without timestamp queries. Work in short windows to tolerate a
// single slow upload. Only the internal scene is resized, never the HUD.
class MinimalFrameBudget {
public:
    float reset(int height) noexcept {
        *this={};
        height_=height;
        const float h=float(std::max(1,height));
        ceiling_=scale_=std::clamp(810.f/h,.20f,1.f);
        floor_=std::min(ceiling_,std::max(.20f,648.f/h));
        return scale_;
    }
    float observe(int height,double frameMs) noexcept {
        if (height!=height_) return reset(height);
        if (!std::isfinite(frameMs) || frameMs<=0.) return scale_;
        constexpr double budget=1000./30.;
        // Bound each sample so a load or a focus change cannot dominate.
        total_+=std::min(frameMs,2.*budget);
        if (++count_<16u) return scale_;
        const double mean=total_/count_;
        count_=0;
        total_=0.;
        const float step=ceiling_*.10f;
        const float next=std::min(ceiling_,scale_+step);
        const double ratio=double(next)/double(scale_);
        if (mean>budget*1.01 && scale_>floor_) {
            scale_=std::max(floor_,scale_-step);
            fast_=0;
        } else if (next>scale_ && mean*ratio*ratio<budget*.88) {
            if (++fast_>=6u) {
                scale_=next;
                fast_=0;
            }
        } else fast_=0;
        return scale_;
    }
private:
    int height_{};
    float ceiling_{},floor_{},scale_{};
    unsigned fast_{},count_{};
    double total_{};
};

// Limit the 3D viewport only. The output chain and the HUD stay native.
enum class FrameTarget { Default, P1440_60, P2160_60, Native };
// Full-size HDR, depth and motion targets can coexist with the previous
// frame until its GPU fence completes. Keep a little headroom for that
// transient allocation and avoid retrying a failed promotion in a loop.
class LargeTargetGuard {
public:
    void reset(unsigned width,unsigned height) {
        *this={};
        large_=std::uint64_t(width)*height>=3200ull*1800ull;
    }
    void sample(const gfx::Statistics& stats) {
        if (!large_ || stats.frameId<=last_) return;
        last_=stats.frameId;
        const auto limit=stats.gpuMemoryBudgetBytes;
        const auto reserve=std::min<std::uint64_t>(limit/8u,768ull<<20);
        if ((limit && stats.gpuMemoryUsageBytes>limit-reserve) ||
            stats.uploadFenceWaitMilliseconds>4. || stats.pendingStreamedMeshes>96u)
            holdUntil_=std::max(holdUntil_,last_+90u);
    }
    void changed(float from,float to,std::uint64_t frame) {
        if (!large_) return;
        settleUntil_=frame+8u;
        if (to>from) lastRise_=frame;
        else if (to<from && lastRise_ && frame>=lastRise_ && frame-lastRise_<150u) {
            holdUntil_=std::max(holdUntil_,frame+600u);
            lastRise_=0;
        }
    }
    bool settling(std::uint64_t frame) const { return frame<settleUntil_; }
    bool canRaise(std::uint64_t frame) const { return frame>=holdUntil_; }
private:
    bool large_{};
    std::uint64_t last_{},lastRise_{},holdUntil_{},settleUntil_{};
};
class SixtyHzBudget {
public:
    float reset(int width,int height,FrameTarget target) noexcept {
        *this={};
        width_=width;
        height_=height;
        target_=target;
        guard_.reset(unsigned(std::max(width,0)),unsigned(std::max(height,0)));
        const float h=target==FrameTarget::P1440_60?1440.f:2160.f;
        ceiling_=std::clamp(std::min(h/float(std::max(1,height)),
            (h*16.f/9.f)/float(std::max(1,width))),.25f,1.f);
        return scale_=ceiling_;
    }
    float observe(int width,int height,const gfx::Statistics& stats,double intervalMs) noexcept {
        if (width!=width_ || height!=height_) return reset(width,height,target_);
        if (stats.frameId<=lastFrame_) return scale_;
        lastFrame_=stats.frameId;
        guard_.sample(stats);
        const bool measured=stats.gpuTimingFrameId>lastGpu_ && stats.gpuTimingFrameId<=lastFrame_ &&
            lastFrame_-stats.gpuTimingFrameId<=8 && std::isfinite(stats.gpuMilliseconds) && stats.gpuMilliseconds>0.;
        if (measured) {
            lastGpu_=stats.gpuTimingFrameId;
            missing_=0;
        } else if (missing_<8) {
            ++missing_;
            return scale_;
        }
        const double ms=measured?stats.gpuMilliseconds:intervalMs;
        if (!std::isfinite(ms) || ms<=0. || ms>150.) return scale_;
        if (settle_) { --settle_; return scale_; }
        constexpr double budget=1000./60.;
        filtered_=filtered_==0.?ms:filtered_*.75+std::min(ms,2.*budget)*.25;
        const double ratio=filtered_/budget;
        const float floor=std::min(ceiling_,std::max(.25f,.5f*ceiling_));
        // Six steps take a native-sized viewport to the DLSS Quality
        // input ratio. Preserve this rung when using the 60 Hz override.
        const float step=ceiling_/18.f;
        const float next=std::min(ceiling_,scale_+step);
        const float previous=scale_;
        if (ratio>(measured?.985:1.04) && scale_>floor) {
            fast_=0;
            if (++slow_<4) return scale_;
            scale_=std::max(floor,scale_-(ratio>1.3?2.f:1.f)*step);
        } else if (next>scale_ && guard_.canRaise(lastFrame_) && ratio*double(next/scale_)*double(next/scale_)<.92) {
            slow_=0;
            if (++fast_<48) return scale_;
            scale_=next;
        } else {
            slow_=fast_=0;
            return scale_;
        }
        // Ignore queued work from the previous resolution.
        guard_.changed(previous,scale_,lastFrame_);
        settle_=8;
        slow_=fast_=0;
        filtered_=0.;
        return scale_;
    }
private:
    LargeTargetGuard guard_;
    FrameTarget target_{};
    int width_{},height_{};
    float ceiling_{1.f},scale_{1.f};
    unsigned fast_{},slow_{},missing_{},settle_{};
    double filtered_{};
    std::uint64_t lastFrame_{},lastGpu_{};
};

enum class MaxScaleMode { Fixed, Temporal, RtxTemporal, DlssQuality };
inline constexpr float dlssQualityScale=2.f/3.f;

inline bool supportsRtxProfile(const gfx::Capabilities& caps) noexcept {
    return caps.nativeDirect3D12 && caps.nvidiaAdapter && caps.rayTracingTier>=11u && caps.hardwareRayTracing;
}

// Operate on a copy of the user's graphics settings. In particular, a
// custom profile derived from Max owns its scale, budget and upscaler.
inline MaxScaleMode configureMaxBudget(gfx::GraphicsSettings& settings,const gfx::Capabilities& caps,
                                      GraphicsPreset preset,bool interactive) noexcept {
    if (!interactive || preset!=GraphicsPreset::Max || !caps.nativeDirect3D12) return MaxScaleMode::Fixed;
    settings.gpuProfiling=true;
    if (!supportsRtxProfile(caps)) return MaxScaleMode::Temporal;
    settings.gpuTargetHz=30;
    return caps.vendorUpscaling?MaxScaleMode::DlssQuality:MaxScaleMode::RtxTemporal;
}

// Resize only on sustained GPU pressure. A resize invalidates temporal history.
class TemporalScaleBudget {
public:
    float reset(float requested,MaxScaleMode mode=MaxScaleMode::Temporal,
                unsigned width=0,unsigned height=0,std::uint64_t dedicatedBytes=0) noexcept {
        *this={};
        mode_=mode;
        guard_.reset(width,height);
        ceiling_=scale_=requested;
        // A 4K swap chain at 2/3 starts near 1440p. Keep the requested
        // ceiling so a fast adapter can return to full detail on this run.
        if ((mode==MaxScaleMode::RtxTemporal || mode==MaxScaleMode::DlssQuality) &&
            std::uint64_t(width)*height>=3200u*1800u && dedicatedBytes<=(12ull<<30))
            scale_=std::min(requested,dlssQualityScale);
        return scale_;
    }
    float observe(const gfx::Statistics& stats,double frameMs) noexcept {
        guard_.sample(stats);
        // If NGX was available at startup but failed to reconstruct, let
        // engine TAA use intermediate scales on its way back to native.
        if (mode_==MaxScaleMode::DlssQuality && scale_==dlssQualityScale &&
            stats.frameId>lastObserved_ && stats.temporalUpscaling && !stats.dlssActive && !stats.fsr2Active)
            mode_=MaxScaleMode::RtxTemporal;
        return observe(stats.frameId,stats.gpuTimingFrameId,stats.gpuMilliseconds,frameMs);
    }
    float observe(std::uint64_t current,std::uint64_t gpuFrame,double gpuMs,double frameMs=0.) noexcept {
        // Old queued samples and first-use target work are not a
        // representative cost for another allocation decision at 4K.
        if (mode_==MaxScaleMode::Fixed || guard_.settling(current)) return scale_;
        const bool valid=gpuFrame && gpuFrame<=current && gpuFrame>lastFrame_ &&
            gpuMs>0. && std::isfinite(gpuMs);
        if (mode_!=MaxScaleMode::Temporal) {
            if (current<=lastObserved_) return scale_;
            lastObserved_=current;
            if (valid && current-gpuFrame<=8u) {
                lastFrame_=gpuFrame;
                missing_=0;
                return observeRtx(current,gpuMs,false);
            }
            // Avoid counting the same asynchronous GPU measurement twice.
            // If timing never arrives, fall back to real frame intervals.
            if (missing_<8u) { ++missing_; return scale_; }
            if (frameMs<=0. || !std::isfinite(frameMs)) return scale_;
            return observeRtx(current,frameMs,true);
        }
        // Preserve the existing non-RTX policy.
        if (!valid) return scale_;
        lastFrame_=gpuFrame;
        const float floor=std::min(.70f,ceiling_);
        if (gpuMs>31. && scale_>floor) {
            fast_=0;
            if (++slow_>=24u) {
                const float lower=std::max(floor,step(-1));
                guard_.changed(scale_,lower,current);
                scale_=lower;
                lastFrame_=current;
                slow_=0;
            }
            return scale_;
        }
        slow_=0;
        const float next=std::min(ceiling_,step(1));
        const double ratio=double(next)/double(scale_);
        if (next>scale_ && guard_.canRaise(current) && gpuMs*ratio*ratio<24.) {
            if (++fast_>=180u) {
                guard_.changed(scale_,next,current);
                scale_=next;
                lastFrame_=current;
                fast_=0;
            }
        } else fast_=0;
        return scale_;
    }
private:
    // The RTX renderer adjusts ray, reflection and fog work at these scales.
    // Keep an exact 2/3 input for DLSS and stay there until it too runs late.
    LargeTargetGuard guard_;
    static constexpr std::array rungs{1.f,.85f,.75f,dlssQualityScale,.60f,.55f,.50f};
    float observeRtx(std::uint64_t current,double ms,bool wall) noexcept {
        if (wall!=wallTiming_) {
            wallTiming_=wall;
            count_=nextSample_=fast_=0;
        }
        samples_[nextSample_]=ms;
        if (++nextSample_==samples_.size()) nextSample_=0;
        if (count_<samples_.size()) ++count_;
        if (count_<samples_.size()) return scale_;

        // Reject one-off upload and focus stalls. Weight the fourth sample
        // lightly so alternating fast and slow scenery is still detected.
        auto sorted=samples_;
        std::sort(sorted.begin(),sorted.end());
        const double cost=sorted[2]*.75+sorted[3]*.25;
        constexpr double deadline=1000./30.;
        // Reserve time for presentation and UI outside the GPU queries.
        // In the wall-clock fallback a paced 33.3 ms interval is on target.
        const bool slow=cost>(wall?deadline*1.04:deadline*.925);
        const bool neural=mode_==MaxScaleMode::DlssQuality;
        const float minimum=std::min(ceiling_,wall?dlssQualityScale:rungs.back());
        float next=scale_;
        if (slow && scale_>minimum) {
            // Predict the required pixel count instead of spending several
            // seconds walking every scale. Check the result before going
            // below 2/3 or switching from DLSS to engine reconstruction.
            const float floor=scale_>dlssQualityScale?dlssQualityScale:minimum;
            const float desired=scale_*float(std::sqrt(29.5/cost));
            next=floor;
            if (!neural || scale_<=dlssQualityScale) {
                for (float rung:rungs) {
                    if (rung<scale_ && rung>=floor && rung<=desired) { next=rung; break; }
                }
            }
        } else {
            // Reclaim detail one tier at a time after sustained headroom.
            float higher=ceiling_;
            for (float rung:rungs) {
                if (rung>scale_ && rung<higher && (!neural || rung<=dlssQualityScale)) higher=rung;
            }
            const double ratio=double(higher)/double(scale_);
            if (higher>scale_ && guard_.canRaise(current) && cost*ratio*ratio<26.) {
                if (++fast_>=60u) next=higher;
            } else fast_=0;
        }
        if (next!=scale_) {
            guard_.changed(scale_,next,current);
            // All earlier GPU samples belong to the previous dimensions.
            lastFrame_=current;
            count_=nextSample_=fast_=0;
            scale_=next;
        }
        return scale_;
    }
    float step(int direction) const noexcept {
        return (std::round(scale_*20.f)+float(direction))/20.f;
    }
    float ceiling_=1.f,scale_=1.f;
    MaxScaleMode mode_=MaxScaleMode::Temporal;
    std::uint64_t lastFrame_{},lastObserved_{};
    unsigned slow_{},fast_{},missing_{},count_{},nextSample_{};
    std::array<double,5> samples_{};
    bool wallTiming_{};
};

}
