#include "game.hpp"
#include "city_preload.hpp"
#include "display.hpp"

#include <algorithm>
#include <iostream>

namespace relay::app {

Game::Game(rf::Platform& platform,gfx::Renderer& renderer,RacingAudio& audio,Interface& ui,
           std::filesystem::path data,Preferences prefs)
    : platform_(platform),renderer_(renderer),persistence_(std::move(data)),
      scene_(renderer,layout_),ui_(ui),audio_(audio),menu_(std::move(prefs.menu)),
      garageTuning_(prefs.tuning),workshop_(prefs.workshop),body_(prefs.body) {
    view_=prefs.view;
    if (!persistence_.empty()) {
        championship_.load(persistence_/"championship.txt");
        if (!playableCar(championship_.model)) {
            championship_.model=productionCar;
            championship_.tune=garageTuning_[unsigned(productionCar)];
        }
        try {
            records_=RaceRecords::load(persistence_/"race-records.txt");
        } catch (const std::exception& error) {
            recordsSaveBlocked_=true;
            recordsNotice_="Race records could not be read. New times are available for this session.";
            std::cerr<<"Apex Relay could not load race-records.txt: "<<error.what()<<'\n';
        }
        try {
            if (auto saved=Career::load(persistence_/"career.txt")) {
                career_=std::move(*saved);
                careerSaveReady_=true;
            }
        } catch (const std::exception& error) {
            careerSaveBlocked_=true;
            std::cerr<<"Apex Relay could not load career.txt: "<<error.what()<<'\n';
        }
    }
    refreshSaveActions();
    menu_.audioAvailable=audio_.available();
    menu_.radioAvailable=!audio_.radioInfo().station.empty();
    syncAudioSettings();
    if (platform_.window) {
        menu_.fullscreen=fullscreen(platform_);
        platform_.setVSync(menu_.vsync);
    }
    setGraphics();
}
Game::~Game() {
    cityPreload_.reset();
    effects_.release(renderer_);
    benchmarkEffects_.release(renderer_);
}

void Game::syncAudioSettings() {
    audio_.setMaster(audioGain(menu_.audio.master));
    if (menu_.audio.radio==0u) radioToastTime_=0.f;
}
void Game::startInteractive(PerformanceTrace* trace,LoadingScreen& loading) {
    performanceTrace_=trace;
    loadingScreen_=&loading;
    interactiveTuning_=true;
    setGraphics();
}
void Game::setGraphics() {
    menu_.graphics.renderer.viewDistance=std::max(cityMinimumViewDistance,menu_.graphics.renderer.viewDistance);
    menu_.preset=matchGraphicsPreset(menu_.graphics,menu_.graphicsTier);
    auto settings=menu_.graphics.renderer;
    const auto scaleMode=configureMaxBudget(settings,renderer_.capabilities(),menu_.preset,interactiveTuning_);
    adaptiveTemporalScale_=scaleMode!=MaxScaleMode::Fixed;
    adaptiveMinimal_=interactiveTuning_ && menu_.preset==GraphicsPreset::Minimal;
    if (adaptiveMinimal_) settings.renderScale=minimalBudget_.reset(platform_.height);
    temporalScale_.reset(settings.renderScale,scaleMode);
    if (performanceTrace_) settings.gpuProfiling=true;
    renderer_.setSettings(settings);
    scene_.setGraphics(menu_.graphics);
    effects_.configure(menu_.graphics.particles,menu_.graphics.decals);
    benchmarkEffects_.configure(menu_.graphics.particles,menu_.graphics.decals);
}

void Game::updateDrivingScale(double frameMs) {
    if (!adaptiveTemporalScale_ && !adaptiveMinimal_) return;
    float scale;
    if (adaptiveMinimal_) scale=minimalBudget_.observe(platform_.height,frameMs);
    else {
        const auto& stats=renderer_.statistics();
        scale=temporalScale_.observe(stats.frameId,stats.gpuTimingFrameId,stats.gpuMilliseconds);
    }
    auto settings=renderer_.settings().requested;
    if (scale==settings.renderScale) return;
    settings.renderScale=scale;
    renderer_.setSettings(settings);
}

} // namespace relay::app
