#include "game.hpp"
#include "city_preload.hpp"
#include "load_progress.hpp"
#include "loading_screen.hpp"
#include <iostream>
#include <tuple>

namespace relay::app {

void Game::startCityPreload(V3 origin) {
    if (cityPreload_ || preloadUnavailable_) return;
    try {
        cityPreload_=std::make_unique<CityPreload>(renderer_,layout_,origin);
        preloadOrigin_=origin;
    } catch (const std::system_error& error) {
        preloadUnavailable_=true;
        std::clog<<"Apex Relay city preload: "<<error.what()<<'\n';
    }
}

void Game::preloadMenuCity() {
    const bool beforeDrive=screen_==Screen::Title || screen_==Screen::Difficulty ||
        screen_==Screen::CareerRoster;
    if (!loadingScreen_ || !beforeDrive || scene_.cityReady() || race_ || quit_ || preloadUnavailable_) return;
    if (!cityPreload_) {
        const auto approach=layout_.track(Venue::River).at(-74.f);
        const bool startingCareer=screen_==Screen::CareerRoster || pendingCareerCharacter_.has_value();
        startCityPreload(startingCareer?newCareerSpawn().first:
            lastOpenPosition_?lastOpenPosition_->first:layout_.recoveryPoint(approach.position,approach.tangent).first);
    }
    if (cityPreload_) cityPreload_->serviceMenuFrame();
}

void Game::prepareCity(std::optional<V3> start,const Race* race,float radius) {
    loadingDistrictVisible_=false;
    const bool ready=scene_.cityReady();
    if (ready && !start && !race) return;
    const auto started=Clock::now();
    bool visible=loadingScreen_ && !ready;
    bool cancelled=false;
    if (visible) {
        loadingScreen_->beginCancelable("Preparing Glassport");
        cancelled=loadingScreen_->skipRequested();
    }
    const auto abort=[&] {
        if (cancelled) throw LoadingAborted{};
    };
    abort();
    const auto progress=[&](std::string_view phase,float completion,bool force=false) {
        if (!loadingScreen_ || (ready && !visible &&
            (completion>=1.f || Clock::now()-started<std::chrono::milliseconds(100)))) {
            cancelled|=pollLoadEvents(platform_,bool(loadingScreen_));
            return;
        }
        if (!visible) {
            loadingScreen_->beginCancelable(phase);
            visible=true;
        }
        loadingScreen_->update(phase,completion,force);
        cancelled|=loadingScreen_->skipRequested();
    };

    const float cityCompletion=race?.75f:.87f;
    const auto cityProgress=[&](std::string_view phase,float completion) {
        if (completion<1.f) progress(phase,completion*cityCompletion);
    };
    const auto warmDistrict=[&](V3 origin,float distance) {
        scene_.warmCity(origin,distance,[&](std::string_view phase,float completion) {
            cityProgress(phase,completion);
            abort();
        });
    };
    if (!ready && loadingScreen_ && !cityPreload_)
        startCityPreload(start.value_or(layout_.event(Venue::River).position));
    if (ready) {
        if (start) warmDistrict(*start,radius);
    } else if (cityPreload_) {
        auto preloaded=cityPreload_->finish([&](std::string_view phase,float completion) {
            cityProgress(phase,completion*.90f);
            abort();
        });
        cityPreload_.reset();
        scene_.prepare(cityProgress,preloadOrigin_,std::move(preloaded),preloadOrigin_);
        abort();
        if (start) {
            if (rf::flatDistance(*start,preloadOrigin_)>.01f) warmDistrict(*start,std::max(radius,173.f));
            else if (radius>130.f) warmDistrict(*start,radius);
        }
    } else {
        scene_.prepare(cityProgress,start);
        // Let the synchronous fallback constructor establish ownership before aborting.
        abort();
        if (start && radius>130.f) warmDistrict(*start,radius);
    }
    if (race) scene_.prepareDrivingVehicles(*race,[&](std::string_view phase,float completion) {
        if (completion<1.f) progress(phase,cityCompletion+(.88f-cityCompletion)*completion);
        abort();
    });
    loadingDistrictVisible_=visible;
    abort();
}

void Game::prepareDrivingView(Race& drive,const WeatherFrame& weather,bool headlights,
                              std::optional<CareerCharacter> character) {
    const auto started=Clock::now();
    bool visible=loadingDistrictVisible_;
    loadingDistrictVisible_=false;
    drive.setTrafficEnabled(menu_.npcTraffic);
    drive.setWeather(weather);
    drive.carLights=headlights;
    const auto update=[&](std::string_view phase,float completion) {
        // A visible loading screen handles F12 and cancellation in one event
        // pass. Poll separately only while no progress overlay is displayed.
        if (loadingScreen_ && (visible || Clock::now()-started>=std::chrono::milliseconds(90))) {
            if (!visible) {
                loadingScreen_->beginCancelable(phase);
                visible=true;
            }
            loadingScreen_->update(phase,.88f+.12f*completion);
            if (loadingScreen_->skipRequested()) throw LoadingAborted{};
        } else if (pollLoadEvents(platform_,bool(loadingScreen_))) throw LoadingAborted{};
        scene_.setViewport(platform_.width,platform_.height);
    };
    if (character && drive.freeDrive()) {
        update("Preparing the driver",0.f);
        scene_.prepareCareerDriver(*character);
    }
    if (!scene_.preloadDrivingView(drive,effects_,view_,character,update))
        throw LoadingAborted{"The driving view could not fit in the streaming budget."};
    if (visible) update("Ready to drive",1.f);
}

void Game::cancelLoading(const char* message) {
    if (race_ && !menu_.careerMode) {
        saveOpenPosition();
        menu_.model=activeModel_;
        menu_.tune=activeTune_;
    }
    saveSession(false);
    if (menu_.careerMode) {
        saveCareer();
        std::tie(menu_.model,menu_.tune)=sandboxSetup_;
    }
    if (benchmarkSuite_) finishBenchmarkSuite("Cancelled",false);
    else if (benchmark_) restoreBenchmark(Screen::Title);
    menu_.careerMode=menu_.driveInGarage=menu_.tournamentRace=menu_.worldReturn=false;
    menu_.payout={};
    race_.reset();
    navigation_.clear();
    activeRules_.reset();
    activeEvent_.reset();
    recordedFinish_.reset();
    finishCondition_.reset();
    activeWorkshop_=activeRepair_=nullptr;
    towPending_=false;
    effects_.clear();
    impacts_.clear();
    setMap(false);
    show(Screen::Title);
    menu_.status=message;
}

} // namespace relay::app
