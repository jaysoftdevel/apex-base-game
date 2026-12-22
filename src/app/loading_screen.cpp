#include "loading_screen.hpp"
#include "hud.hpp"
#include "load_progress.hpp"
#include <frontier/renderer.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace relay::app {
LoadingScreen::LoadingScreen(rf::Platform& platform,const std::filesystem::path& profile)
    : platform_(platform),shell_(platform,"APEX RELAY"),screenshots_(profile) {}

void LoadingScreen::begin(std::string_view phase,bool animate) {
    start(phase,animate,false);
}

void LoadingScreen::select(Scene& scene,Interface& ui,rf::gfx::Renderer& renderer,LoadingCar car) {
    scene_=&scene;
    ui_=&ui;
    renderer_=&renderer;
    car_=car;
    finishStartup();
}

void LoadingScreen::beginCancelable(std::string_view phase) {
    start(phase,false,true);
}

void LoadingScreen::start(std::string_view phase,bool animate,bool cancelable) {
    completion_=0.f;
    clock_={};
    if (car_) scene_->cameraCut();
    cancelable_=cancelable;
    skipRequested_=false;
    (void)animate;
    update(phase,0.f,true);
}

void LoadingScreen::loadBackdrop(std::unique_ptr<StartupFilm> film,jsd::Image artwork) {
    film.reset();
    backdrop_=std::move(artwork);
    ++filmIndex_;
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
    if (car_) {
        const int percent=int(completion_*100.f);
        platform_.dimensions();
        const bool changed=phase!=lastPhase_ || percent!=lastPercent_ ||
            platform_.width!=lastWidth_ || platform_.height!=lastHeight_;
        if (!clock_.sample(now,force,changed)) return;
        lastPhase_=phase;
        lastPercent_=percent;
        lastWidth_=platform_.width;
        lastHeight_=platform_.height;
        if (platform_.width<=0 || platform_.height<=0) return;
        scene_->setViewport(platform_.width,platform_.height);
        scene_->loadingShot(*car_,clock_.elapsed);
        ui_->loadingStrip(*car_,phase,completion_,clock_.elapsed,cancelable_);
        renderer_->end();
        if (screenshot) screenshots_.submit([this]{return renderer_->captureRgba();});
        platform_.present();
        return;
    }
    const bool phaseChanged=phase!=lastPhase_;
    if (!force && now-lastDraw_<std::chrono::milliseconds(16)) return;


    platform_.dimensions();
    if (platform_.width<=0 || platform_.height<=0) return;
    const int percent=static_cast<int>(std::lround(completion_*100.f));
    constexpr float opening=1.f;
    if (!force && !phaseChanged && percent==lastPercent_ && opening==lastOpening_ &&
        platform_.width==lastWidth_ && platform_.height==lastHeight_) return;

    const std::string label=cancelable_?std::string(phase)+"  /  Esc or B to cancel":std::string(phase);
    if (screenshot) screenshots_.finish();
    rf::gfx::FramePixels frame{};
    shell_.presentLoading(label,percent,{backdrop_.width,backdrop_.height,filmIndex_,backdrop_.rgba},opening,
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
