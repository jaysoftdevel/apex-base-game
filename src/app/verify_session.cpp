#include "game.hpp"
#include <fstream>
#include <iostream>
#include <jsd/project.hpp>
#include <sstream>

namespace relay::app {

void Game::verifySession() {
    const auto require=[](bool condition,const char* message) {
        if (!condition) throw std::runtime_error(message);
    };
    require(!menu_.hasManualSave && !menu_.canContinue,"An empty profile already had a checkpoint");
    constexpr auto selected=productionCar;
    require(menu_.model==selected,"The default model was not the Daybreak 20");
    constexpr auto chargerIndex=unsigned(UpgradePart::Supercharger);
    act({TitleGarage});
    act({GarageEngineMap});
    act({GaragePaint});
    require(screen_==Screen::PaintShop,"The garage did not open the paint studio");
    act({PaintSelect});
    require(bodyPartsForCar().installed.paint==0u,"A paint preview was saved without applying it");
    act({PaintApply});
    goBack();
    act({GarageTuning});
    act({int(chargerIndex),1,int(UpgradeTier::Performance)});
    require(screen_==Screen::Tuning && menu_.tune.parts[chargerIndex]==UpgradeTier::Performance,
        "The supercharger was not purchasable through the performance workshop");
    goBack();
    if (audio_.available()) {
        const auto track=audio_.radioInfo();
        require(menu_.radioOn && menu_.radioAvailable && !track.track.empty(),
            "The workshop did not have an active radio catalogue");
        Controls keyboard(platform_);
        const auto nextKey=[&](bool mapOpen) {
            SDL_Event input{};
            input.key.type=vl::sdl::keyDown;
            input.key.keysym={sdl::keypadPlus,'+',0,0};
            require(SDL_PushEvent(&input)==1,"Could not submit the workshop song shortcut");
            return keyboard.poll(false,false,mapOpen);
        };
        const auto music=nextKey(false);
        require(music.radioNext,"Keypad Plus did not request the next workshop track");
        updateMusic(music);
        const auto next=audio_.radioInfo();
        require(next.station==track.station && next.track!=track.track &&
            radioToast_.track==next.track,"The workshop did not play and identify the next song");
        const auto mapZoom=nextKey(true);
        require(mapZoom.ui.mapZoom==1 && !mapZoom.radioNext,"The music shortcut consumed map zoom");
        const auto volume=menu_.audio.radio;
        menu_.audio.radio=0u;
        syncAudioSettings();
        updateMusic(nextKey(false));
        require(audio_.radioInfo().track==next.track && radioToastTime_==0.f,
            "A muted workshop radio accepted the skip shortcut");
        menu_.audio.radio=volume;
        syncAudioSettings();
    }
    const auto garageProfile=loadPreferences(persistence_);
    require(menu_.model==selected && garageProfile.menu.model==selected &&
        garageProfile.tuning[unsigned(selected)].power==1u &&
        garageProfile.tuning[unsigned(selected)].parts[chargerIndex]==UpgradeTier::Performance &&
        garageProfile.workshop[unsigned(selected)].has(UpgradePart::Supercharger,UpgradeTier::Performance) &&
        garageProfile.body[unsigned(selected)].installed.paint==1u,
        "The garage did not save the Daybreak 20 and its tune");
    goBack();
    act({TitleOpenWorld});
    require(screen_==Screen::Difficulty,"Open World did not show difficulty selection");
    act({int(DriverSkill::Expert)});
    require(screen_==Screen::Race && race_->openWorld() && race_->racers.front().vehicle.model==selected,
        "Open World did not start with the Daybreak 20");
    auto& car=race_->racers.front().vehicle;
    require(car.bodyStyle.paint==1u,"The paint selection did not make it into Open World");
    const auto previousView=view_;
    view_=CameraView::Cockpit;
    scene_.cameraCut();
    const auto driver=render(1.f/60.f,{},false);
    require(rf::distance(driver.position,car.state.position)<1.1f &&
        rf::dot(driver.direction,rf::transformVector(car.pose(1.f),{0,0,1}))>.94f,
        "The Daybreak 20 cockpit camera missed the driver's seat");
    view_=previousView;
    scene_.cameraCut();
    car.fuel=car.spec().tank*.31f;
    car.damage.body=.23f;
    const auto body=car.bodyStyle;
    const auto cityPosition=car.state.position;
    const auto fuel=car.fuel;
    const auto destination=layout_.facilityWaypoint(Facility::BodyWorks);
    navigation_.select(cityLayout(),cityPosition,destination);
    weather_.advance(211.);
    const auto weatherTime=weather_.sample().seconds;
    show(Screen::Pause);
    act({7});
    require(menu_.hasManualSave,"Save Game did not create its slot");
    act({9});
    require(screen_==Screen::Title && menu_.canContinue,"Pause did not save and return to the title");
    act({0});
    require(screen_==Screen::Race && race_->openWorld() && menu_.difficulty==DriverSkill::Expert &&
        race_->racers.front().vehicle.model==selected &&
        race_->racers.front().vehicle.setup.superchargerBoostBar>0.f &&
        rf::length(race_->racers.front().vehicle.state.position-cityPosition)<.002f &&
        race_->racers.front().vehicle.fuel==fuel && race_->racers.front().vehicle.bodyStyle==body &&
        std::abs(race_->racers.front().vehicle.damage.body-.23f)<1e-5f &&
        weather_.sample().seconds==weatherTime && navigation_.target() &&
        navigation_.target()->name==destination.name,"Continue did not restore the full open-world session");

    Input enter;
    enter.ui.accept=true;
    const auto& restricted=layout_.event(Venue::ExchangeCircuit);
    race_->racers.front().vehicle.place(race_->world(),restricted.position,restricted.forward);
    tick(1.f/60.f,enter);
    require(race_->openWorld() && menu_.status.starts_with("Eligible classes "),
        "An upgraded car entered an event outside its class");
    const auto& start=layout_.event(Venue::MeridianCircuit);
    race_->racers.front().vehicle.place(race_->world(),start.position,start.forward);
    tick(1.f/60.f,enter);
    require(!race_->openWorld() && race_->racers.size()==fieldSize && menu_.worldReturn,
        "An Open World race did not enter with seven opponents");
    for (unsigned i=2;i<fieldSize;++i)
        require(race_->opponent(i).pace>race_->opponent(i-1).pace &&
            race_->opponent(i).reaction>race_->opponent(i-1).reaction,"The opponents do not form a skill ladder");
    const auto expertPace=race_->opponent(1).pace;
    for (unsigned i=0;i<690;++i) race_->tick(1.f/120.f,{.throttle=.6f});
    const auto rival=race_->racers[3].vehicle.state;
    const auto clock=race_->elapsed();
    const auto distance=race_->racers[3].progress.distance;
    require(saveSession(false),"The race checkpoint could not be written");
    race_.reset();
    show(Screen::Title);
    act({0});
    require(screen_==Screen::Race && race_ && race_->racers.size()==fieldSize && race_->elapsed()==clock &&
        rf::length(race_->racers[3].vehicle.state.position-rival.position)<.002f &&
        rf::length(race_->racers[3].vehicle.state.velocity-rival.velocity)<.002f &&
        race_->racers[3].progress.distance==distance,"Continue did not restore the active race grid");

    jsd::project::atomicWrite(persistence_/"continue.txt","APEX_RELAY_SESSION 2\n");
    const auto* previousRace=race_.get();
    loadSession(false);
    require(race_.get()==previousRace && menu_.status=="Could not load this save.",
        "A damaged checkpoint changed the active game");
    show(Screen::Pause);
    act({8});
    require(screen_==Screen::Race && race_->openWorld() && race_->racers.front().vehicle.fuel==fuel,
        "Load Game did not restore the independent manual slot");
    show(Screen::Title);
    act({TitleGarage});
    act({GarageTuning});
    act({int(chargerIndex),1,int(UpgradeTier::Factory)});
    require(menu_.tune.parts[chargerIndex]==UpgradeTier::Factory &&
        performanceParts().has(UpgradePart::Supercharger,UpgradeTier::Performance),
        "Refitting the factory intake lost the purchased supercharger");
    goBack();
    goBack();
    act({TitleCareer});
    require(screen_==Screen::Difficulty,"Career did not require a difficulty");
    act({int(DriverSkill::Rookie)});
    act({1});
    act({3});
    require(screen_==Screen::Race && menu_.careerMode && race_->racers.size()==fieldSize &&
        race_->opponent(1).pace<expertPace && activeRules_->skill==DriverSkill::Rookie,
        "Career did not use the selected difficulty for its seven opponents");
    careerHub(true);
    show(Screen::Tournament);
    act({0});
    require(screen_==Screen::Difficulty,"A championship started from the legacy hub did not require a difficulty");
    act({int(DriverSkill::Skilled)});
    act({0});
    require(screen_==Screen::Race && championship_.difficulty==DriverSkill::Skilled &&
        race_->racers.size()==fieldSize && saveSession(false),"Championship grid or autosave failed");
    race_.reset();
    show(Screen::Title);
    act({0});
    require(screen_==Screen::Race && menu_.tournamentRace && menu_.difficulty==DriverSkill::Skilled &&
        race_->racers.size()==fieldSize,"Championship checkpoint did not restore the grid and difficulty");

    struct ReverseLamps final : gfx::SceneObserver {
        unsigned lights{};
        void lightSubmitted(const gfx::Light& lamp) override {
            if (lamp.radius==9.f && std::abs(lamp.color.g-.98f*lamp.color.r)<1e-5f &&
                std::abs(lamp.color.b-.90f*lamp.color.r)<1e-5f) ++lights;
        }
    } reverse;
    const auto checkReverse=[&](int gear,unsigned count) {
        race_->carLights=false;
        race_->racers.front().vehicle.gear=gear;
        reverse.lights=0;
        renderer_.observe(&reverse);
        render(1.f/60.f,{});
        renderer_.observe(nullptr);
        require(reverse.lights==count,"Reverse light did not match the gear and lamp condition");
    };
    checkReverse(1,0);
    checkReverse(-1,2);
    race_->racers.front().vehicle.damage.detached|=crashPart(CrashPart::RightTaillight);
    checkReverse(-1,1);
    std::cout<<"Daybreak 20, paint, performance tunes, manual save, Continue, active race state, seven opponents, all start modes and reverse lamps verified\n";
}

} // namespace relay::app
