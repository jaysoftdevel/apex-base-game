#include "game.hpp"
#include "city_preload.hpp"
#include "load_progress.hpp"
#include "loading_screen.hpp"
#include <frontier/jobs.hpp>
#include <iostream>
#include <tuple>

namespace relay::app {

void Game::captureLoading(const std::filesystem::path& out) {
    std::filesystem::create_directories(out);
    scene_.setViewport(platform_.width,platform_.height);
    const auto save=[&](const std::string& name) {
        renderer_.end();
        renderer_.check();
        renderer_.validateFrame();
        renderer_.screenshot(out/(name+".ppm"));
    };
    Tune tune;
    tune.parts[unsigned(UpgradePart::Suspension)]=UpgradeTier::Racing;
    tune.parts[unsigned(UpgradePart::Engine)]=UpgradeTier::Performance;
    BodyStyle style;
    style.options[unsigned(BodyPart::Rims)]=2;
    style.options[unsigned(BodyPart::Tint)]=2;
    style.options[unsigned(BodyPart::FrontBumper)]=2;
    auto car=LoadingCar::selected(availableModel(CarClass::SolsticeR),tune,style);
    {
        scene_.loadingShot(car,0.f);
        renderer_.end();
        renderer_.check();
        renderer_.validateFrame();
        auto frame=renderer_.captureRgba();
        jsd::project::writePng({frame.width,frame.height,4,std::move(frame.rgba)},out/"startup.png");
    }
    for (const float t:{0.f,5.5f,6.f,11.5f,12.f,17.5f}) {
        scene_.cameraCut();
        scene_.loadingShot(car,t);
        ui_.loadingStrip(car,"Preparing Glassport",.34f+t*.02f,t,true);
        save("bay-"+std::to_string(int(t)));
    }
    const auto origin=layout_.event(Venue::River).position;
    Race city(layout_,productionCar,{},origin,{0,0,1});
    auto& player=city.racers.front().vehicle;
    const auto& fitment=scene_.vehicleArt(player.model).fitment();
    for (unsigned i=0;i<4;++i) {
        player.place(city.world(),origin,rf::rotate({0,0,1},-float(i)*rf::pi*.5f));
        renderer_.beginUi({.08f,.1f,.12f,1.f});
        ui_.setCompactDrivingHud(i%2!=0u);
        ui_.driving(city,layout_,fitment,CameraView::Chase,false,false,1,careerCarRating(player.model,{}));
        save("compass-"+std::to_string(i));
    }
}

void Game::startCityPreload(V3 origin,bool background) {
    if (cityPreload_ || preloadUnavailable_) return;
    try {
        cityPreload_=std::make_unique<CityPreload>(renderer_,layout_,origin,background);
        preloadOrigin_=origin;
    } catch (const std::system_error& error) {
        preloadUnavailable_=true;
        std::clog<<"Apex Relay city preload: "<<error.what()<<'\n';
    }
}

void Game::preloadMenuCity() {
    // Shader progress callbacks are also an opportunity to advance the
    // selected model before the first live frame, ahead of city uploads.
    if (loadingScreen_ && screen_==Screen::Title && !race_ && !quit_)
        scene_.streamLoadingCar(menu_.model);
    const bool beforeDrive=screen_==Screen::Title || screen_==Screen::Difficulty ||
        screen_==Screen::CareerRoster;
    if (!loadingScreen_ || !beforeDrive || scene_.cityReady() || race_ || quit_ || preloadUnavailable_) return;
    if (!cityPreload_) {
        const auto approach=layout_.track(Venue::River).at(-74.f);
        const bool startingCareer=screen_==Screen::CareerRoster || pendingCareerCharacter_.has_value();
        startCityPreload(startingCareer?newCareerSpawn().first:
            lastOpenPosition_?lastOpenPosition_->first:layout_.recoveryPoint(approach.position,approach.tangent).first,true);
    }
    if (cityPreload_) cityPreload_->serviceMenuFrame();
}

// A single owner-thread handoff for both entry points. Never hold a
// renderer staging scope while servicing a second producer.
std::unique_ptr<CityBuild> Game::joinCityPreload(const Race* race,const LoadingProgress& cityProgress,
                                                 std::size_t& overlapped) {
    overlapped=0;
    const bool overlap=race && race->openWorld() && rf::availableHardwareThreads()>=4u;
    if (overlap && rf::availableHardwareThreads()>=6u) scene_.startTrafficNetwork(*race);
    const auto fleet=overlap?scene_.pendingDrivingVehicles(*race):std::vector<CarClass>{};
    // Measure the actual wait after the menu. Phase names are supplied
    // by the worker and are valid only for the duration of a callback.
    auto since=Clock::now();
    std::string waitingFor;
    const auto timedPhase=[&](std::string_view phase) {
        if (phase==waitingFor) return;
        const auto now=Clock::now();
        if (!waitingFor.empty())
            std::clog<<"Apex Relay city stage  "<<waitingFor<<"  "
                <<std::chrono::duration_cast<std::chrono::milliseconds>(now-since).count()<<" ms wait\n";
        waitingFor=phase;
        since=now;
    };
    auto preloaded=cityPreload_->finish([&](std::string_view phase,float completion) {
        timedPhase(phase);
        cityProgress(phase,completion*.90f);
        if (overlapped<fleet.size() && scene_.stepDrivingVehicle(fleet[overlapped]))
            ++overlapped;
    });
    timedPhase({});
    cityPreload_.reset();
    return preloaded;
}

void Game::prepareCity(std::optional<V3> start,Race* race,float radius) {
    loadingDistrictVisible_=false;
    if (loadingScreen_) {
        const auto* pending=race?race:race_.get();
        auto car=pending?LoadingCar::from(pending->racers.front().vehicle):
            LoadingCar::selected(menu_.model,menu_.tune,bodyPartsForCar().installed);
        loadingScreen_->select(scene_,ui_,renderer_,car);
    }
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
        startCityPreload(start.value_or(layout_.event(Venue::River).position),false);
    // While Glassport builds on its worker, let the existing vehicle worker
    // decode the exact spawn fleet. Both dispatchers are pumped on the owner
    // thread, outside each other's staging scopes. No race state escapes here.
    std::size_t overlapped=0;
    if (ready) {
        if (start) warmDistrict(*start,radius);
    } else if (cityPreload_) {
        auto preloaded=joinCityPreload(loadingScreen_?race:nullptr,[&](std::string_view phase,float completion) {
            cityProgress(phase,completion);
            abort();
        },overlapped);
        // Keep pumping events but let scene ownership and race markers
        // finish switching together before honouring a cancel.
        scene_.prepare(cityProgress,preloadOrigin_,std::move(preloaded),preloadOrigin_);
        abort();
        if (start && (rf::flatDistance(*start,preloadOrigin_)>.01f || radius>CityBuild::entryRadius))
            warmDistrict(*start,std::max(radius,CityBuild::entryRadius));
    } else {
        scene_.prepare(cityProgress,start);
        // Let the synchronous fallback constructor establish ownership before aborting.
        abort();
        if (start && radius>CityBuild::entryRadius) warmDistrict(*start,radius);
    }
    // A new race needs its parking index before the exact near-car pass.
    // The pause menu can enable traffic on an already bound race (no start).
    if (start && race) race->addCityScenery(scene_.cityArt());
    const auto preparedAt=Clock::now();
    if (race) scene_.prepareDrivingVehicles(*race,[&](std::string_view phase,float completion) {
        if (completion<1.f) progress(phase,cityCompletion+(.88f-cityCompletion)*completion);
        abort();
    });
    loadingDistrictVisible_=visible;
    abort();
    if (!ready || race)
        std::clog<<"Apex Relay world entry  "
            <<std::chrono::duration_cast<std::chrono::milliseconds>(preparedAt-started).count()
            <<" ms city wait, "<<std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-preparedAt).count()
            <<" ms vehicles and traffic, "<<overlapped<<" models ready during city build\n";
}

void Game::prepareDrivingView(Race& drive,const WeatherFrame& weather,bool headlights,
                              std::optional<CareerCharacter> character) {
    const auto started=Clock::now();
    bool visible=loadingDistrictVisible_;
    if (loadingScreen_ && !visible)
        loadingScreen_->select(scene_,ui_,renderer_,LoadingCar::from(drive.racers.front().vehicle));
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
    std::clog<<"Apex Relay driving view  "
        <<std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-started).count()
        <<" ms to ready\n";
    if (visible) {
        update("Ready to drive",1.f);
        scene_.cameraCut();
    }
}

void Game::cancelLoading(const char* message) {
    scene_.cameraCut();
    loadingDistrictVisible_=false;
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
