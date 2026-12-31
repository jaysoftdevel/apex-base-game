#include "game.hpp"
#include "loading_screen.hpp"
#include "career_autosave.hpp"
#include "city_preload.hpp"
#include "display.hpp"

#include <algorithm>
#include <iostream>
#include <cstdlib>
#include <string_view>

namespace relay::app {
namespace {
FrameTarget requestedTarget() {
#ifdef _MSC_VER
    char value[24]{};
    std::size_t length{};
    if (getenv_s(&length,value,sizeof(value),"APEX_FRAME_TARGET")) return FrameTarget::Default;
#else
    const auto* value=std::getenv("APEX_FRAME_TARGET");
    if (!value) return FrameTarget::Default;
#endif
    const std::string_view target(value);
    if (target=="native") return FrameTarget::Native;
    if (target=="2160p60") return FrameTarget::P2160_60;
    if (target=="1440p60") return FrameTarget::P1440_60;
    return FrameTarget::Default;
}
}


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
        try {
            careerAutosave_=std::make_unique<CareerAutosave>(
                [path=persistence_/"career.txt"](const Career& snapshot) { snapshot.save(path); });
        } catch (const std::system_error& error) {
            // Preserve saves even if the OS cannot create another thread.
            std::cerr<<"Apex Relay will save careers synchronously: "<<error.what()<<'\n';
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
}

void Game::syncAudioSettings() {
    audio_.setMaster(audioGain(menu_.audio.master));
    if (menu_.audio.radio==0u) radioToastTime_=0.f;
}
void Game::startInteractive(PerformanceTrace* trace,LoadingScreen& loading,Scene::OpeningCar first) {
    performanceTrace_=trace;
    loadingScreen_=&loading;
    interactiveTuning_=true;
    setGraphics();
    // Let the low priority city worker start at the actual spawn while the
    // renderer prepares the showroom. It never submits GPU work itself.
    if (first.model==availableModel(menu_.model)) scene_.startGarage(std::move(first));
    preloadMenuCity();
    loading.update("Preparing showroom",.76f,true);
}

void Game::openShowroom() {
    // All synchronous shader link work finishes before the camera starts.
    loadingScreen_->select(scene_,ui_,renderer_,
        LoadingCar::selected(menu_.model,menu_.tune,bodyPartsForCar().installed));
    loadingScreen_->update("Preparing showroom",.93f,true);
}
void Game::setGraphics() {
    menu_.graphics.renderer.viewDistance=std::max(cityMinimumViewDistance,menu_.graphics.renderer.viewDistance);
    menu_.preset=matchGraphicsPreset(menu_.graphics,menu_.graphicsTier);
    auto settings=menu_.graphics.renderer;
    const auto& caps=renderer_.capabilities();
    const auto target=requestedTarget();
    const bool nativeMax=target==FrameTarget::Native && menu_.preset==GraphicsPreset::Max;
    const auto scaleMode=configureMaxBudget(settings,caps,menu_.preset,interactiveTuning_ && !nativeMax);
    if (nativeMax) {
        settings.renderScale=1.f;
        settings.gpuTargetHz=0;
        settings.frameInterpolation=false;
    }
    adaptiveTemporalScale_=scaleMode!=MaxScaleMode::Fixed;
    adaptiveMinimal_=interactiveTuning_ && menu_.preset==GraphicsPreset::Minimal;
    if (adaptiveMinimal_) settings.renderScale=minimalBudget_.reset(platform_.height);
    settings.renderScale=temporalScale_.reset(settings.renderScale,scaleMode,
        unsigned(std::max(0,platform_.width)),unsigned(std::max(0,platform_.height)),caps.dedicatedVideoMemoryBytes);
    adaptiveSixty_=interactiveTuning_ && !nativeMax && (menu_.preset==GraphicsPreset::High ||
        (menu_.preset==GraphicsPreset::Max && target!=FrameTarget::Default));
    if (adaptiveSixty_) {
        settings.gpuProfiling=true;
        settings.gpuTargetHz=60;
        settings.renderScale=sixtyBudget_.reset(platform_.width,platform_.height,target);
        adaptiveTemporalScale_=false;
    }
    if (performanceTrace_) settings.gpuProfiling=true;
    renderer_.setSettings(settings);
    scene_.setGraphics(menu_.graphics,menu_.preset);
    audio_.setTrafficBudget(menu_.preset);
    effects_.configure(menu_.graphics.particles,menu_.graphics.decals,menu_.preset==GraphicsPreset::Minimal);
}

void Game::updateDrivingScale(double frameMs) {
    if (!adaptiveSixty_ && !adaptiveTemporalScale_ && !adaptiveMinimal_) return;
    float scale;
    if (adaptiveSixty_) scale=sixtyBudget_.observe(platform_.width,platform_.height,renderer_.statistics(),frameMs);
    else if (adaptiveMinimal_) scale=minimalBudget_.observe(platform_.height,frameMs);
    else scale=temporalScale_.observe(renderer_.statistics(),frameMs);
    const auto& active=renderer_.settings().requested;
    if (scale==active.renderScale) return;
    auto settings=active;
    settings.renderScale=scale;
    renderer_.setSettings(settings);
}

} // namespace relay::app
