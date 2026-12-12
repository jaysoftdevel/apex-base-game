#include "game.hpp"
#include "city_preload.hpp"
#include "load_progress.hpp"
#include "loading_screen.hpp"
#include <iostream>

namespace relay::app {

void Game::preloadMenuCity() {
    const bool beforeDrive=screen_==Screen::Title || screen_==Screen::Difficulty;
    if (!loadingScreen_ || !beforeDrive || scene_.cityReady() || race_ || quit_ || preloadUnavailable_) return;
    if (!cityPreload_) {
        const auto approach=layout_.track(Venue::River).at(-74.f);
        preloadOrigin_=lastOpenPosition_?lastOpenPosition_->first:
            layout_.recoveryPoint(approach.position,approach.tangent).first;
        try {
            cityPreload_=std::make_unique<CityPreload>(renderer_,layout_,preloadOrigin_);
        } catch (const std::system_error& error) {
            preloadUnavailable_=true;
            std::clog<<"Apex Relay city preload: "<<error.what()<<'\n';
            return;
        }
    }
    cityPreload_->serviceMenuFrame();
}

void Game::prepareCity(std::optional<V3> start,const Race* race) {
    const bool ready=scene_.cityReady();
    if (ready && !start && !race) return;
    const auto started=Clock::now();
    bool visible=loadingScreen_ && !ready;
    if (visible) loadingScreen_->begin("Preparing Glassport");
    const auto progress=[&](std::string_view phase,float completion) {
        if (!loadingScreen_ || (ready && !visible &&
            (completion>=1.f || Clock::now()-started<std::chrono::milliseconds(100)))) {
            pollLoadEvents(platform_);
            return;
        }
        if (!visible) {
            loadingScreen_->begin(phase);
            visible=true;
        }
        loadingScreen_->update(phase,completion);
    };

    const float cityCompletion=race?.88f:1.f;
    const auto cityProgress=[&](std::string_view phase,float completion) {
        if (!race || completion<1.f) progress(phase,completion*cityCompletion);
    };
    if (ready) {
        if (start) scene_.warmCity(*start,130.f,cityProgress);
    } else if (cityPreload_) {
        auto preloaded=cityPreload_->finish([&](std::string_view phase,float completion) {
            if (!race || completion<1.f) cityProgress(phase,completion*.90f);
        });
        cityPreload_.reset();
        scene_.prepare(cityProgress,start.value_or(preloadOrigin_),std::move(preloaded),preloadOrigin_);
    } else scene_.prepare(cityProgress,start);
    if (race) scene_.prepareDrivingVehicles(*race,[&](std::string_view phase,float completion) {
        if (completion<1.f) progress(phase,cityCompletion+(1.f-cityCompletion)*completion);
    });
    if (visible) loadingScreen_->update("Ready to drive",1.f,true);
}

} // namespace relay::app
