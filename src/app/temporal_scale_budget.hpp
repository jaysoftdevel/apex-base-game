#pragma once

#include "graphics.hpp"

#include <algorithm>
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
    settings.gpuTargetHz=60;
    return caps.vendorUpscaling?MaxScaleMode::DlssQuality:MaxScaleMode::RtxTemporal;
}

// Resize only on sustained GPU pressure. A resize invalidates temporal history.
class TemporalScaleBudget {
public:
    void reset(float requested,MaxScaleMode mode=MaxScaleMode::Temporal) noexcept {
        *this={};
        mode_=mode;
        ceiling_=scale_=requested;
    }
    float observe(std::uint64_t current,std::uint64_t gpuFrame,double gpuMs) noexcept {
        if (mode_==MaxScaleMode::Fixed || !gpuFrame || gpuFrame>current || gpuFrame<=lastFrame_ ||
            gpuMs<=0. || !std::isfinite(gpuMs)) return scale_;
        lastFrame_=gpuFrame;
        const bool quality=mode_==MaxScaleMode::DlssQuality;
        const bool accelerated=mode_==MaxScaleMode::RtxTemporal || quality;
        constexpr double sixtyHz=1000./60.;
        const double upper=accelerated?sixtyHz*1.03:31.;
        const double lower=accelerated?sixtyHz*.88:24.;
        const float floor=std::min(quality?dlssQualityScale:.70f,ceiling_);
        if (gpuMs>upper && scale_>floor) {
            fast_=0;
            if (++slow_>=24u) {
                // DLSS Quality has a fixed input size. Never re-create it
                // for intermediate 5% steps. Retain those steps for TAA.
                scale_=quality?floor:std::max(floor,step(-1));
                lastFrame_=std::max(lastFrame_,current);
                slow_=0;
            }
            return scale_;
        }
        slow_=0;
        const float next=quality?ceiling_:std::min(ceiling_,step(1));
        const double ratio=double(next)/double(scale_);
        if (next>scale_ && gpuMs*ratio*ratio<lower) {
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
    MaxScaleMode mode_=MaxScaleMode::Temporal;
    std::uint64_t lastFrame_{};
    unsigned slow_{},fast_{};
};

}
