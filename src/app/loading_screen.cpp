#include "loading_screen.hpp"
#include "load_progress.hpp"
#include <frontier/renderer.hpp>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <jsd/asset_package.hpp>

namespace relay::app {
namespace {
constexpr auto openingDuration=std::chrono::milliseconds(1450);
}

LoadingScreen::LoadingScreen(rf::Platform& platform,const std::filesystem::path& profile)
    : platform_(platform),shell_(platform,"APEX RELAY"),screenshots_(profile) {}

void LoadingScreen::begin(std::string_view phase,bool animate) {
    start(phase,animate,false);
}

void LoadingScreen::beginCancelable(std::string_view phase) {
    start(phase,false,true);
}

void LoadingScreen::start(std::string_view phase,bool animate,bool cancelable) {
    completion_=0.f;
    cancelable_=cancelable;
    skipRequested_=false;
    openingStart_=animate?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
    update(phase,0.f,true);
}

void LoadingScreen::loadBackdrop(const std::filesystem::path& assetRoot,jsd::Image artwork) {
    if (!artwork.rgba.empty()) {
        backdrop_=std::move(artwork);
        return;
    }
    const auto path=assetRoot/"startup"/"night-grid.jpg";
    try {
        if (!jsd::assetFileExists(path)) return;
        backdrop_=jsd::decodeImage(jsd::readAssetFile(path,2u*1024u*1024u));
    } catch (const std::runtime_error& error) {
        std::clog<<"Apex Relay loading artwork: "<<error.what()<<'\n';
    }
}

void LoadingScreen::update(std::string_view phase,float completion,bool force) {
    bool screenshot=false;
    skipRequested_|=pollLoadEvents(platform_,true,&screenshot);
    force|=screenshot;
    // Simultaneous Esc and F12 refer to this load, never the next one.
    if (cancelable_ && skipRequested_ && !screenshot) return;
    if (std::isfinite(completion))
        completion_=std::max(completion_,std::clamp(completion,0.f,1.f));
    const auto now=std::chrono::steady_clock::now();
    const bool phaseChanged=phase!=lastPhase_;
    if (!force && !phaseChanged && now-lastDraw_<std::chrono::milliseconds(33)) return;

    platform_.dimensions();
    if (platform_.width<=0 || platform_.height<=0) return;
    const int percent=static_cast<int>(std::lround(completion_*100.f));
    const float opening=openingStart_==std::chrono::steady_clock::time_point{}?1.f:
        std::clamp(std::chrono::duration<float>(now-openingStart_)/openingDuration,0.f,1.f);
    if (!force && !phaseChanged && percent==lastPercent_ && opening==lastOpening_ &&
        platform_.width==lastWidth_ && platform_.height==lastHeight_) return;

    const std::string label=cancelable_?std::string(phase)+"  /  Esc or B to cancel":std::string(phase);
    if (screenshot) screenshots_.finish();
    rf::gfx::FramePixels frame{};
    shell_.presentLoading(label,percent,{backdrop_.width,backdrop_.height,0u,backdrop_.rgba},opening,
                          screenshot?&frame:nullptr);
    if (screenshot) screenshots_.submit([&]{return std::move(frame);});
    lastPhase_=phase;
    lastPercent_=percent;
    lastOpening_=opening;
    lastWidth_=platform_.width;
    lastHeight_=platform_.height;
    lastDraw_=now;
}

} // namespace relay::app
